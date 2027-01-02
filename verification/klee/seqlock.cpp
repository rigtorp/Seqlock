// SPDX-License-Identifier: MIT
// Copyright Erik Rigtorp <erik@rigtorp.se>

#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <klee/klee.h>
#include <limits>
#include <type_traits>

// Expose Seqlock::seq_ in this single-TU KLEE harness to seed wraparound.
#define private public
#include <rigtorp/Seqlock.h>
#undef private

struct Bytes3 {
  std::uint8_t a, b, c;
};

struct Odd12 {
  std::uint32_t a, b, c;
};

struct Data24 {
  std::uint64_t a, b, c;
};

struct Data128 {
  std::uint64_t v[16];
};

template <typename T> static void verify_roundtrip(const char *name) {
  static_assert(sizeof(rigtorp::Seqlock<T>) % 128 == 0,
                "Seqlock<T> size must be a multiple of 128");

  rigtorp::Seqlock<T> sl;

  T init = sl.load();
  T zero;
  std::memset(&zero, 0, sizeof(T));
  klee_assert(std::memcmp(&init, &zero, sizeof(T)) == 0);

  T x;
  T y;
  klee_make_symbolic(&x, sizeof(T), name);
  klee_make_symbolic(&y, sizeof(T), name);

  sl.store(x);
  T r1 = sl.load();
  klee_assert(std::memcmp(&r1, &x, sizeof(T)) == 0);

  sl.store(y);
  T r2 = sl.load();
  klee_assert(std::memcmp(&r2, &y, sizeof(T)) == 0);
}

static void verify_seq_wraparound() {
  rigtorp::Seqlock<Data24> sl;
  sl.seq_.store(std::numeric_limits<std::size_t>::max() - 1,
                std::memory_order_relaxed);

  Data24 x;
  Data24 y;
  klee_make_symbolic(&x, sizeof(x), "wrap_x");
  klee_make_symbolic(&y, sizeof(y), "wrap_y");

  sl.store(x);
  klee_assert(sl.seq_.load(std::memory_order_relaxed) == 0);
  Data24 r1 = sl.load();
  klee_assert(std::memcmp(&r1, &x, sizeof(x)) == 0);

  sl.store(y);
  klee_assert(sl.seq_.load(std::memory_order_relaxed) == 2);
  Data24 r2 = sl.load();
  klee_assert(std::memcmp(&r2, &y, sizeof(y)) == 0);
}

int main() {
  verify_roundtrip<std::uint8_t>("u8");
  verify_roundtrip<Bytes3>("bytes3");
  verify_roundtrip<std::uint32_t>("u32");
  verify_roundtrip<Odd12>("odd12");
  verify_roundtrip<Data24>("data24");
  verify_roundtrip<Data128>("data128");
  verify_seq_wraparound();
  return 0;
}
