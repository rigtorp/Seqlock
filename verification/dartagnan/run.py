#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright Erik Rigtorp <erik@rigtorp.se>
"""Hardware memory-model verification of Seqlock with Dartagnan (Dat3M)."""

import argparse
import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path


def replace(header, original, replacement):
    if header.count(original) != 1:
        raise SystemExit(f"Expected exactly one Dartagnan rewrite target: {original!r}")
    return header.replace(original, replacement, 1)


def compile_ll(args, harness, header, ll_file):
    with tempfile.TemporaryDirectory(prefix="seqlock-dartagnan-") as directory:
        include = Path(directory)
        destination = include / "rigtorp/Seqlock.h"
        destination.parent.mkdir()
        destination.write_text(header)
        compile_cmd = [
            args.clang,
            "-std=c++11",
            "-S",
            "-emit-llvm",
            "-O1",
            "-I",
            str(include),
            str(harness),
            "-o",
            str(ll_file),
        ]
        subprocess.run(compile_cmd, check=True)


def run_model(args, ll_file, cat_dir, label, cat_file, target, expect_fail=False):
    log = args.output / f"{label}.log"
    command = [
        args.dartagnan,
        str(cat_dir / cat_file),
        f"--target={target}",
        f"--bound={args.bound}",
        "--property=program_spec,cat_spec",
        str(ll_file),
    ]
    print(f"{label}: cat={cat_file}, target={target}, bound={args.bound}", flush=True)
    env = dict(os.environ)
    env["DAT3M_OUTPUT"] = str(args.output.resolve())
    try:
        result = subprocess.run(
            command,
            check=False,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            timeout=args.timeout,
            env=env,
        )
    except subprocess.TimeoutExpired as error:
        log.write_bytes(error.stdout or b"")
        raise SystemExit(f"{label}: timed out; see {log}") from error
    log.write_text(result.stdout)

    if expect_fail:
        if re.search(r"Result:\s+FAIL\b", result.stdout):
            print(f"  detected expected FAIL; {log}", flush=True)
            return
    else:
        if re.search(r"Result:\s+PASS\b", result.stdout):
            print(f"  PASS; {log}", flush=True)
            return
        # Spin-loops in Seqlock::load() can spin arbitrarily many times while a
        # writer holds an odd sequence number, so bounded unrolling reports
        # UNKNOWN ("Not fully unrolled loops") when no violation exists within
        # the bound.
        if (
            re.search(r"Result:\s+UNKNOWN\b", result.stdout)
            and "Not fully unrolled loops" in result.stdout
        ):
            print(
                f"  bounded safe (no violation up to bound={args.bound}); {log}",
                flush=True,
            )
            return

    print(result.stdout)
    raise SystemExit(
        f"{label}: unexpected result (exit {result.returncode}); see {log}"
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dartagnan", default="dartagnan")
    parser.add_argument("--clang", default="clang++")
    parser.add_argument("--bound", type=int, default=4)
    parser.add_argument("--timeout", type=int, default=120, help="seconds per model")
    parser.add_argument("--output", type=Path, default=Path("build/dartagnan"))
    args = parser.parse_args()
    if args.bound < 1 or args.timeout < 1:
        parser.error("bound and timeout must be positive")
    for tool in (args.dartagnan, args.clang):
        if not shutil.which(tool):
            parser.error(
                f"{tool} not found; use the pinned Nix environment in README.md"
            )
    args.output.mkdir(parents=True, exist_ok=True)

    root = Path(__file__).resolve().parents[2]
    harness = Path(__file__).with_name("seqlock.cpp").resolve()
    header = (root / "include/rigtorp/Seqlock.h").read_text()

    dat3m_home = os.environ.get("DAT3M_HOME")
    if not dat3m_home:
        raise SystemExit(
            "DAT3M_HOME not set; use the pinned Nix environment in README.md"
        )
    cat_dir = Path(dat3m_home) / "cat"

    ll_file = args.output / "seqlock.ll"
    compile_ll(args, harness, header, ll_file)

    models = (
        ("x86-tso", "tso.cat", "tso"),
        ("arm64", "aarch64.cat", "arm8"),
        ("riscv", "riscv.cat", "riscv"),
        ("power", "power.cat", "power"),
        ("rc11", "rc11.cat", "c11"),
    )
    for label, cat_file, target in models:
        run_model(args, ll_file, cat_dir, label, cat_file, target)

    # Sanity-check that weakening the reader acquire fence fails on ARM64.
    mutated = replace(
        header, "std::atomic_thread_fence(std::memory_order_acquire);", ""
    )
    mutated_ll = args.output / "seqlock-mutated.ll"
    compile_ll(args, harness, mutated, mutated_ll)
    run_model(
        args,
        mutated_ll,
        cat_dir,
        "arm64-relaxed-reader-fence",
        "aarch64.cat",
        "arm8",
        expect_fail=True,
    )


if __name__ == "__main__":
    main()
