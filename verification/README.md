# Formal Verification

All verification tools are pinned in the root [flake.nix](../flake.nix)
(`nixos-26.11`). From the repository root on Linux:

```sh
nix run .#genmc       # Bounded RC11 & IMM model checking + fence mutations
nix run .#klee        # Symbolic execution across payload sizes 1..128 bytes
nix run .#dartagnan   # Hardware .cat memory models (x86-TSO, ARM64, RISC-V, POWER, RC11)
nix run .#verify      # Run all three suites
```

Logs are written to `build/{genmc,klee,dartagnan}/`.

## Suites

### GenMC (`verification/genmc/`)
- **Tool:** GenMC 0.20.0 (LLVM 20).
- **Checks:** Two-word payload (`{a, a ^ mask}`) with one writer (2 stores) and
  1–2 readers (2 consecutive `load()`s each), asserting checksum integrity (no
  torn reads) and monotonicity (`second.a >= first.a`) under both `-rc11` and
  `-imm`.
- **Mutations:** Weakens or removes each of the four synchronization points in
  `Seqlock.h` (`reader-acquire`, `reader-fence`, `writer-fence`,
  `writer-release`) and requires GenMC to catch an assertion violation on each.

### KLEE (`verification/klee/`)
- **Tool:** KLEE 3.3 (Clang/LLVM 19).
- **Checks:** Symbolic roundtrip (`klee_make_symbolic`), zero-initialization,
  memory safety, and `sizeof(Seqlock<T>) % 128 == 0` alignment across payload
  sizes `1`, `3`, `4`, `12`, `24`, and `128` bytes, plus `size_t` sequence
  wraparound parity.

### Dartagnan (`verification/dartagnan/`)
- **Tool:** Dat3M / Dartagnan 4.5.0 (Clang 20 LLVM IR).
- **Checks:** Bounded safety (`--bound=4`) across `tso.cat` (`x86-tso`),
  `aarch64.cat` (`arm64`), `riscv.cat` (`riscv`), `power.cat` (`power`), and
  `rc11.cat` (`rc11`), plus an ARM64 mutation sanity check removing the reader
  acquire fence (expected `FAIL`).
