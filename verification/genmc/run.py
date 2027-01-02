#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright Erik Rigtorp <erik@rigtorp.se>
"""Bounded RC11 and IMM verification of Seqlock and its memory ordering."""

import argparse
import re
import shutil
import subprocess
import tempfile
from pathlib import Path


def replace(header, original, replacement):
    if header.count(original) != 1:
        raise SystemExit(f"Expected exactly one GenMC rewrite target: {original!r}")
    return header.replace(original, replacement, 1)


def check(
    args,
    harness,
    label,
    header,
    writes,
    readers,
    reads=2,
    model="rc11",
    expected_error=None,
):
    with tempfile.TemporaryDirectory(prefix="seqlock-genmc-") as directory:
        include = Path(directory)
        destination = include / "rigtorp/Seqlock.h"
        destination.parent.mkdir()
        destination.write_text(header)
        command = [
            args.genmc,
            f"-{model}",
            "-disable-mm-detector",
            "-disable-estimation",
            f"-unroll={args.unroll}",
            "--",
            "-std=c++11",
            "-O0",
            "-fno-vectorize",
            "-fno-slp-vectorize",
            "-D_GLIBCXX_GCC_GTHR_H",
            "-include",
            "bits/gthr-single.h",
            "-D__gthread_yield=__thread_yield",
            "-include",
            "iosfwd",
            "-D_GLIBCXX_OSTREAM_H=1",
            f"-I{include}",
            f"-DSEQLOCK_WRITES={writes}",
            f"-DSEQLOCK_READERS={readers}",
            f"-DSEQLOCK_READS={reads}",
            str(harness),
        ]
        print(
            f"{label}: model={model}, writes={writes}, readers={readers}, reads={reads}",
            flush=True,
        )
        log = args.output / f"{label}.log"
        try:
            result = subprocess.run(
                command,
                check=False,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                timeout=args.timeout,
            )
        except subprocess.TimeoutExpired as error:
            log.write_bytes(error.stdout or b"")
            raise SystemExit(f"{label}: timed out; see {log}") from error
        log.write_text(result.stdout)

    if expected_error:
        if result.returncode == 42 and re.search(expected_error, result.stdout):
            print(f"  detected expected error; {log}", flush=True)
            return
    else:
        executions = re.search(
            r"Number of complete executions explored: (\d+)", result.stdout
        )
        if (
            result.returncode == 0
            and "No errors were detected." in result.stdout
            and executions
            and int(executions[1]) > 0
        ):
            print(f"  passed, {executions[1]} complete executions; {log}", flush=True)
            return

    print(result.stdout)
    raise SystemExit(
        f"{label}: unexpected result (exit {result.returncode}); see {log}"
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--genmc", default="genmc")
    parser.add_argument("--unroll", type=int, default=8)
    parser.add_argument("--timeout", type=int, default=120, help="seconds per check")
    parser.add_argument("--output", type=Path, default=Path("build/genmc"))
    args = parser.parse_args()
    if args.unroll < 1 or args.timeout < 1:
        parser.error("unroll and timeout must be positive")
    if not shutil.which(args.genmc):
        parser.error("genmc not found; use the pinned Nix environment in README.md")
    args.output.mkdir(parents=True, exist_ok=True)

    root = Path(__file__).resolve().parents[2]
    harness = Path(__file__).with_name("seqlock.cpp").resolve()
    header = (root / "include/rigtorp/Seqlock.h").read_text()

    for model in ("rc11", "imm"):
        check(
            args,
            harness,
            f"{model}-single-reader",
            header,
            writes=2,
            readers=1,
            reads=2,
            model=model,
        )
        check(
            args,
            harness,
            f"{model}-two-readers",
            header,
            writes=2,
            readers=2,
            reads=2,
            model=model,
        )

    mutations = (
        (
            "reader-acquire",
            "seq0 = seq_.load(std::memory_order_acquire);",
            "seq0 = seq_.load(std::memory_order_relaxed);",
            r"Assertion violation",
        ),
        (
            "reader-fence",
            "std::atomic_thread_fence(std::memory_order_acquire);",
            "",
            r"Assertion violation",
        ),
        (
            "writer-fence",
            "std::atomic_thread_fence(std::memory_order_release);",
            "",
            r"Assertion violation",
        ),
        (
            "writer-release",
            "seq_.store(seq0 + 2, std::memory_order_release);",
            "seq_.store(seq0 + 2, std::memory_order_relaxed);",
            r"Assertion violation",
        ),
    )
    for label, original, mutated, expected_error in mutations:
        check(
            args,
            harness,
            f"relaxed-{label}",
            replace(header, original, mutated),
            writes=2,
            readers=1,
            reads=1,
            model="rc11",
            expected_error=expected_error,
        )


if __name__ == "__main__":
    main()
