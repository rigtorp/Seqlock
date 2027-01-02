# Seqlock.h

[![CI](https://github.com/rigtorp/Seqlock/actions/workflows/ci.yml/badge.svg)](https://github.com/rigtorp/Seqlock/actions/workflows/ci.yml)
[![Verification](https://github.com/rigtorp/Seqlock/actions/workflows/verification.yml/badge.svg)](https://github.com/rigtorp/Seqlock/actions/workflows/verification.yml)
[![License](https://img.shields.io/badge/license-MIT-blue.svg)](https://raw.githubusercontent.com/rigtorp/Seqlock/master/LICENSE)

Implementation of [seqlock](https://en.wikipedia.org/wiki/Seqlock) in
C++11.

A seqlock can be used as an alternative to
[a readers-writer lock](https://en.wikipedia.org/wiki/Readers%E2%80%93writer_lock). It
will never block the writer and doesn't require any memory bus locks.

The implementation is data-race-free under the C++11 memory model,
portable across x86-64, ARM64, RISC-V, and POWER, and
[verified](#formal-verification) via bounded model checking and
symbolic execution with GenMC (RC11/IMM), KLEE, and Dartagnan
(`tso`, `aarch64`, `riscv`, `power`, `rc11`).

## Example

```cpp
#include <rigtorp/Seqlock.h>
#include <thread>

struct Data {
  std::size_t a, b, c;
};
rigtorp::Seqlock<Data> sl;
sl.store({0, 0, 0});
auto t = std::thread([&] {
  for (;;) {
    auto d = sl.load();
    if (d.a + 100 == d.b && d.c == d.a + d.b) {
      return;
    }
  }
});
sl.store({100, 200, 300});
t.join();
```

## Usage

Create a seqlock (value-initialized, or with an initial value):

```cpp
struct Data {
  std::size_t a, b, c;
};
rigtorp::Seqlock<Data> sl;
rigtorp::Seqlock<Data> sl_init({1, 2, 3});
```

Store a value (can only be called from a single thread):

```cpp
sl.store({1, 2, 3});
```

Load a value (can be called from multiple threads):

```cpp
auto v = sl.load();
```

## Implementation

Implementing the seqlock in portable C++11 is quite tricky. The basic
seqlock implementation loads the sequence number, then loads a
non-atomic `value_`, and finally loads the sequence number again.
Under the C++11 memory model, concurrent access to a non-atomic
`value_` is a data race (undefined behavior), so the compiler may
assume `value_` is not concurrently modified and hoist the load out
of the loop. Moreover, `seq1 = seq_.load(std::memory_order_acquire)`
does not prevent preceding loads from being reordered after it.

```cpp
T load() const noexcept {
  T copy;
  size_t seq0, seq1;
  do {
    seq0 = seq_.load(std::memory_order_acquire);
    copy = value_;
    seq1 = seq_.load(std::memory_order_acquire);
  } while (seq0 != seq1 || seq0 & 1);
  return copy;
}
```

Compiling this code specialized for `int` with `g++-5.2 -std=c++11 -O3` yields
the following assembly:

```text
0000000000401ad0 <_ZNK7rigtorp7SeqlockIiLm64EE4loadEv>:
  // copy = value_;
  401ad0:	8b 47 08             	mov    0x8(%rdi),%eax
  401ad3:	0f 1f 44 00 00       	nopl   0x0(%rax,%rax,1)
  // do {
  //   seq0 = seq_.load(std::memory_order_acquire);
  401ad8:	48 8b 0f             	mov    (%rdi),%rcx
  //   seq1 = seq_.load(std::memory_order_acquire);
  401adb:	48 8b 17             	mov    (%rdi),%rdx
  // } while (seq0 != seq1 || seq0 & 1);
  401ade:	48 39 ca             	cmp    %rcx,%rdx
  401ae1:	75 f5                	jne    401ad8 <_ZNK7rigtorp7SeqlockIiLm64EE4loadEv+0x8>
  401ae3:	83 e2 01             	and    $0x1,%edx
  401ae6:	75 f0                	jne    401ad8 <_ZNK7rigtorp7SeqlockIiLm64EE4loadEv+0x8>
  // return copy;
  401ae8:	f3 c3                	repz retq
  401aea:	66 0f 1f 44 00 00    	nopw   0x0(%rax,%rax,1)
```

We see that the compiler hoisted the load of the protected data
*before* `seq_.load(std::memory_order_acquire)`—a GCC bug
([GCC Bug 78778](https://gcc.gnu.org/bugzilla/show_bug.cgi?id=78778),
affecting GCC 5 through 7.3) uncovered while working on this library.
Even after GCC fixed that bug, a non-atomic `copy = value_` is still a
data race in C++11 and unsafe on weakly ordered architectures.
Interestingly, `clang++-3.7 -std=c++11 -O3` happens to emit the
expected x86-64 instruction order:

```text
0000000000401520 <_ZNK7rigtorp7SeqlockIiLm64EE4loadEv>:
  // do {
  //   seq0 = seq_.load(std::memory_order_acquire);
  401520:	48 8b 0f             	mov    (%rdi),%rcx
  //   copy = value_;
  401523:	8b 47 08             	mov    0x8(%rdi),%eax
  //   seq1 = seq_.load(std::memory_order_acquire);
  401526:	48 8b 17             	mov    (%rdi),%rdx
  // } while (seq0 != seq1 || seq0 & 1);
  401529:	f6 c1 01             	test   $0x1,%cl
  40152c:	75 f2                	jne    401520 <_ZNK7rigtorp7SeqlockIiLm64EE4loadEv>
  40152e:	48 39 d1             	cmp    %rdx,%rcx
  401531:	75 ed                	jne    401520 <_ZNK7rigtorp7SeqlockIiLm64EE4loadEv>
  // return copy;
  401533:	c3                   	retq
  401534:	66 2e 0f 1f 84 00 00 	nopw   %cs:0x0(%rax,%rax,1)
  40153b:	00 00 00
  40153e:	66 90                	xchg   %ax,%ax
```

There are two ways to fix this in portable C++11:

* Make the location of the protected data dependent on the sequence
  number by storing multiple instances of the data and selecting which
  one to read from based on the sequence number. This avoids concurrent
  access to the same payload bytes, but requires extra space.
* Following Hans-J. Boehm's
  [Can Seqlocks Get Along With Programming Language Memory Models?](http://www.hpl.hp.com/techreports/2012/HPL-2012-68.pdf),
  store the payload as an array of `std::atomic<std::uintptr_t>` words
  accessed with `std::memory_order_relaxed` (copied to/from `T` via
  `std::memcpy`), paired with `std::atomic_thread_fence(std::memory_order_acquire)`
  in `load()` and `std::atomic_thread_fence(std::memory_order_release)`
  in `store()`.

Earlier versions of this library used a non-atomic `value_` with
`std::atomic_signal_fence`, which was a data race under the C++11 memory
model and only worked on x86-TSO. The current implementation uses the
second approach—it is data-race-free in C++11 and portable across
weakly ordered architectures (ARM64, RISC-V, POWER) while emitting zero
hardware fence instructions on x86-64:

```cpp
T load() const noexcept {
  Word buf[kNumWords];
  std::size_t seq0, seq1;
  do {
    seq0 = seq_.load(std::memory_order_acquire);
    for (std::size_t i = 0; i < kNumWords; ++i) {
      buf[i] = data_[i].load(std::memory_order_relaxed);
    }
    std::atomic_thread_fence(std::memory_order_acquire);
    seq1 = seq_.load(std::memory_order_relaxed);
  } while (seq0 != seq1 || (seq0 & 1));

  T copy;
  std::memcpy(&copy, buf, sizeof(T));
  return copy;
}
```

Compiled for `Seqlock<int>` with `clang++ 20 -std=c++11 -O3`:

**x86-64** (zero hardware barrier instructions):

```asm
; load()
.LBB0_1:
  movq  8(%rdi), %rcx     ; seq0 = seq_.load(acquire)
  movq  (%rdi), %rax      ; data_[0].load(relaxed)
  movq  8(%rdi), %rdx     ; seq1 = seq_.load(relaxed)
  testb $1, %cl
  jne   .LBB0_1
  cmpq  %rdx, %rcx
  jne   .LBB0_1
  retq

; store()
  movq  8(%rdi), %rax
  leaq  1(%rax), %rcx
  movq  %rcx, 8(%rdi)     ; seq_.store(seq0 + 1, relaxed)
  movl  %esi, %ecx
  movq  %rcx, (%rdi)      ; data_[0].store(buf[0], relaxed)
  addq  $2, %rax
  movq  %rax, 8(%rdi)     ; seq_.store(seq0 + 2, release)
  retq
```

**ARM64 (AArch64)** (`ldar` / `dmb ishld` in `load()`, `dmb ish` / `stlr` in `store()`):

```asm
; load()
.LBB0_1:
  add   x8, x0, #8
  ldar  x9, [x8]          ; seq0 = seq_.load(acquire)
  ldr   x8, [x0]          ; data_[0].load(relaxed)
  dmb   ishld             ; atomic_thread_fence(acquire)
  ldr   x10, [x0, #8]     ; seq1 = seq_.load(relaxed)
  tbnz  w9, #0, .LBB0_1
  cmp   x9, x10
  b.ne  .LBB0_1
  mov   w0, w8
  ret

; store()
  ldr   x8, [x0, #8]
  add   x10, x0, #8
  mov   w11, w1
  add   x9, x8, #1
  add   x8, x8, #2
  str   x9, [x0, #8]      ; seq_.store(seq0 + 1, relaxed)
  dmb   ish               ; atomic_thread_fence(release)
  str   x11, [x0]         ; data_[0].store(buf[0], relaxed)
  stlr  x8, [x10]         ; seq_.store(seq0 + 2, release)
  ret
```

**RISC-V (RV64A)** (`fence r, rw` in `load()`, `fence rw, w` in `store()`):

```asm
; load()
.LBB0_1:
  ld    a2, 8(a0)         ; seq0 = seq_.load(acquire)
  fence r, rw
  ld    a1, 0(a0)         ; data_[0].load(relaxed)
  fence r, rw             ; atomic_thread_fence(acquire)
  ld    a3, 8(a0)         ; seq1 = seq_.load(relaxed)
  andi  a4, a2, 1
  bnez  a4, .LBB0_1
  bne   a2, a3, .LBB0_1
  mv    a0, a1
  ret

; store()
  ld    a2, 8(a0)
  slli  a1, a1, 32
  srli  a1, a1, 32
  addi  a3, a2, 1
  addi  a2, a2, 2
  sd    a3, 8(a0)         ; seq_.store(seq0 + 1, relaxed)
  fence rw, w             ; atomic_thread_fence(release)
  sd    a1, 0(a0)         ; data_[0].store(buf[0], relaxed)
  fence rw, w             ; seq_.store(seq0 + 2, release)
  sd    a2, 8(a0)
  ret
```

Because C++11 does not expose pure `LoadLoad` or `StoreStore` fences
(like Linux's `smp_rmb()` / `smp_wmb()`), a few architecture-specific
micro-optimizations are intentionally omitted:

* On ARM64, `store()` emits `dmb ish` (a full inner-shareable barrier,
  since ARM64 has no `LoadStore` + `StoreStore`-only barrier) instead
  of `dmb ishst` (`StoreStore` only); `load()` (`ldar` + `dmb ishld`)
  already matches the Linux kernel.
* On RISC-V, `load()` and `store()` emit `fence r, rw` and `fence rw, w`
  instead of `fence r, r` and `fence w, w`.
* For large `T`, compilers generally will not auto-vectorize the
  `std::atomic<Word>` copy loop into SIMD loads/stores (e.g. AVX/NEON).

Staying in standard C++11 avoids inline assembly so the header remains
portable and directly verifiable by GenMC, KLEE, and Dartagnan.

`T` must satisfy `std::is_trivially_copyable` and
`std::is_default_constructible`. Additionally, the data and sequence
counter are aligned and padded to a multiple of 128 bytes to prevent
false sharing with adjacent data.

References:

* [fast reader/writer lock for gettimeofday 2.5.30](http://lwn.net/Articles/7388/)
* [Linux Kernel Sequence counters and sequential locks](https://docs.kernel.org/locking/seqlock.html)
* [Can Seqlocks Get Along With Programming Language Memory Models?](http://www.hpl.hp.com/techreports/2012/HPL-2012-68.pdf)
  ([slides](http://safari.ece.cmu.edu/MSPC2012/slides_posters/boehm-slides.pdf))
* [WG21 P1478: Byte-wise atomic memcpy](https://wg21.link/p1478)
* [C/C++11 mappings to processors](https://www.cl.cam.ac.uk/~pes20/cpp/cpp0xmappings.html)
* C++ Standard: [`[atomics.fences]`](https://eel.is/c++draft/atomics.fences) and
  [`[intro.races]`](https://eel.is/c++draft/intro.races)
* [x86-TSO: A Rigorous and Usable Programmer’s Model for x86 Multiprocessors][x86-mm]
* [A Tutorial Introduction to the ARM and POWER Relaxed Memory Models][arm-mm]

[x86-mm]: http://www.cl.cam.ac.uk/~pes20/weakmemory/cacm.pdf
[arm-mm]: http://www.cl.cam.ac.uk/~pes20/ppc-supplemental/test7.pdf

## Testing

Run the test suite with:

```sh
cmake --preset debug && cmake --build --preset debug && ctest --preset debug
```

* Single-threaded alignment, default/initial-value construction, and
  store/load tests.
* Multithreaded fuzz tests across 12-, 24-, and 128-byte payloads
  checking both torn-read freedom and per-reader monotonicity.

## Formal Verification

All verification tools are pinned in [flake.nix](flake.nix)
(`nixos-26.11`). From the repository root on Linux:

```sh
nix run .#genmc       # Bounded RC11 & IMM model checking + synchronization mutations
nix run .#klee        # Symbolic execution across 1-, 3-, 4-, 12-, 24-, and 128-byte payloads
nix run .#dartagnan   # Bounded .cat memory models (x86-TSO, ARM64, RISC-V, POWER, RC11)
nix run .#verify      # Run all three suites
```

Logs are written to `build/{genmc,klee,dartagnan}/`.

* **[GenMC](https://github.com/MPI-SWS/genmc)** (`verification/genmc/`,
  GenMC 0.20.0 / LLVM 20): Two-word payload (`{a, a ^ mask}`) with one
  writer (2 stores) and 1–2 readers (2 consecutive `load()`s each),
  asserting checksum integrity (no torn reads) and monotonicity
  (`second.a >= first.a`) under both `-rc11` and `-imm`. Also weakens or
  removes each of the four synchronization points in `Seqlock.h`
  (`reader-acquire`, `reader-fence`, `writer-fence`, `writer-release`)
  and requires GenMC to catch an assertion violation on each.
* **[KLEE](https://klee-se.org/)** (`verification/klee/`, KLEE 3.3 /
  Clang 19): Symbolic roundtrip (`klee_make_symbolic`),
  default/initial-value construction, memory safety, and
  `sizeof(Seqlock<T>) % 128 == 0` alignment across payload sizes `1`,
  `3`, `4`, `12`, `24`, and `128` bytes, plus `size_t` sequence
  wraparound parity.
* **[Dartagnan (Dat3M)](https://github.com/hernanponcedeleon/Dat3M)**
  (`verification/dartagnan/`, Dat3M 4.5.0 / Clang 20 LLVM IR): Bounded
  safety (`--bound=4`) across `tso.cat` (`x86-tso`), `aarch64.cat`
  (`arm64`), `riscv.cat` (`riscv`), `power.cat` (`power`), and
  `rc11.cat` (`rc11`), plus an ARM64 mutation sanity check removing the
  reader acquire fence (expected `FAIL`).

## About

This project was created by [Erik Rigtorp](http://rigtorp.se)
<[erik@rigtorp.se](mailto:erik@rigtorp.se)>.
