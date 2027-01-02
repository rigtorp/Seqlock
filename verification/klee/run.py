#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright Erik Rigtorp <erik@rigtorp.se>
"""Symbolic execution of Seqlock across payload sizes with KLEE."""

import argparse
import re
import shutil
import subprocess
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--klee", default="klee")
    parser.add_argument("--clang", default="clang++")
    parser.add_argument("--timeout", type=int, default=120, help="seconds")
    parser.add_argument("--output", type=Path, default=Path("build/klee"))
    args = parser.parse_args()
    if args.timeout < 1:
        parser.error("timeout must be positive")
    for tool in (args.klee, args.clang):
        if not shutil.which(tool):
            parser.error(
                f"{tool} not found; use the pinned Nix environment in README.md"
            )
    args.output.mkdir(parents=True, exist_ok=True)

    root = Path(__file__).resolve().parents[2]
    harness = Path(__file__).with_name("seqlock.cpp").resolve()
    bitcode = args.output / "seqlock.bc"
    klee_out = args.output / "klee-out"
    if klee_out.exists():
        shutil.rmtree(klee_out)

    compile_cmd = [
        args.clang,
        "-std=c++11",
        "-emit-llvm",
        "-c",
        "-g",
        "-O0",
        "-Xclang",
        "-disable-O0-optnone",
        "-I",
        str(root / "include"),
        str(harness),
        "-o",
        str(bitcode),
    ]
    print("klee: compiling harness to LLVM bitcode", flush=True)
    subprocess.run(compile_cmd, check=True)

    klee_cmd = [
        args.klee,
        f"--output-dir={klee_out}",
        "--exit-on-error",
        "--optimize",
        str(bitcode),
    ]
    print(
        "klee: running symbolic execution across payload sizes 1..128 bytes", flush=True
    )
    log = args.output / "klee.log"
    try:
        result = subprocess.run(
            klee_cmd,
            check=False,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            timeout=args.timeout,
        )
    except subprocess.TimeoutExpired as error:
        log.write_bytes(error.stdout or b"")
        raise SystemExit(f"klee: timed out; see {log}") from error
    log.write_text(result.stdout)

    errors = list(klee_out.glob("*.err"))
    completed = re.search(r"KLEE: done: completed paths = (\d+)", result.stdout)
    if result.returncode == 0 and not errors and completed and int(completed[1]) > 0:
        print(f"  passed, {completed[1]} completed path(s); {log}", flush=True)
        return

    print(result.stdout)
    raise SystemExit(
        f"klee: unexpected result (exit {result.returncode}, errors={len(errors)}); see {log}"
    )


if __name__ == "__main__":
    main()
