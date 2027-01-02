// SPDX-License-Identifier: MIT
// Copyright Erik Rigtorp <erik@rigtorp.se>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <iostream>
#include <rigtorp/Seqlock.h>
#include <thread>
#include <vector>

namespace {

struct Bytes3 {
  std::uint8_t a, b, c;
};

struct NonZeroDefault {
  std::uint32_t a = 42;
  std::uint32_t b = 1337;
};

struct Odd12 {
  std::uint32_t a, b, c;

  static Odd12 make(std::size_t n) {
    const std::uint32_t x = static_cast<std::uint32_t>(n);
    const std::uint32_t y = x + 100u;
    const std::uint32_t z = x + y;
    return {x, y, z};
  }

  bool valid() const { return a + 100u == b && c == a + b; }
  std::uint64_t seq() const { return a; }
};

struct Data24 {
  std::uint64_t a, b, c;

  static Data24 make(std::size_t n) {
    const std::uint64_t x = static_cast<std::uint64_t>(n);
    const std::uint64_t y = x + 100u;
    const std::uint64_t z = x + y;
    return {x, y, z};
  }

  bool valid() const { return a + 100u == b && c == a + b; }
  std::uint64_t seq() const { return a; }
};

struct Data128 {
  std::uint64_t v[16];

  static Data128 make(std::size_t n) {
    Data128 d;
    for (std::size_t i = 0; i < 16; ++i) {
      d.v[i] = static_cast<std::uint64_t>(n) + i;
    }
    return d;
  }

  bool valid() const {
    for (std::size_t i = 1; i < 16; ++i) {
      if (v[i] != v[0] + i) {
        return false;
      }
    }
    return true;
  }

  std::uint64_t seq() const { return v[0]; }
};

template <typename T> void check_basic() {
  static_assert(sizeof(rigtorp::Seqlock<T>) % 128 == 0,
                "Seqlock<T> size must be a multiple of 128");

  rigtorp::Seqlock<T> sl;
  T init = sl.load();
  T zero;
  std::memset(&zero, 0, sizeof(T));
  if (std::memcmp(&init, &zero, sizeof(T)) != 0) {
    std::terminate();
  }
}

template <typename T>
void fuzz_test(const char *name, std::size_t num_readers,
               std::size_t iterations) {
  rigtorp::Seqlock<T> sl;
  sl.store(T::make(0));

  std::atomic<bool> start(false);
  std::atomic<std::size_t> remaining(num_readers);
  std::vector<std::thread> readers;
  readers.reserve(num_readers);

  for (std::size_t i = 0; i < num_readers; ++i) {
    readers.push_back(std::thread([&sl, &start, &remaining, iterations]() {
      while (!start.load(std::memory_order_acquire)) {
      }
      std::uint64_t prev = 0;
      for (std::size_t iter = 0; iter < iterations; ++iter) {
        const T copy = sl.load();
        const std::uint64_t cur = copy.seq();
        if (!copy.valid() || cur < prev) {
          std::terminate();
        }
        prev = cur;
      }
      remaining.fetch_sub(1, std::memory_order_release);
    }));
  }

  start.store(true, std::memory_order_release);

  std::size_t counter = 0;
  while (remaining.load(std::memory_order_acquire) > 0) {
    sl.store(T::make(++counter));
  }
  std::cout << name << ": " << counter << " writes" << std::endl;

  for (auto &t : readers) {
    t.join();
  }

  const T final_val = sl.load();
  if (!final_val.valid() || final_val.seq() != counter) {
    std::terminate();
  }
}

} // namespace

int main(int, char *[]) {
  using namespace rigtorp;

  // Alignment and value-initialization checks across payload sizes
  check_basic<std::uint8_t>();
  check_basic<Bytes3>();
  check_basic<int>();
  check_basic<Odd12>();
  check_basic<Data24>();
  check_basic<Data128>();

  // Non-zero default-constructed T and initial-value constructor checks
  {
    Seqlock<NonZeroDefault> sl;
    const NonZeroDefault init = sl.load();
    if (init.a != 42 || init.b != 1337) {
      std::terminate();
    }

    NonZeroDefault custom;
    custom.a = 7;
    custom.b = 99;
    Seqlock<NonZeroDefault> sl2(custom);
    const NonZeroDefault init2 = sl2.load();
    if (init2.a != 7 || init2.b != 99) {
      std::terminate();
    }
  }

  // Sequential store/load check
  {
    Seqlock<int> sl;
    sl.store(1);
    if (sl.load() != 1) {
      std::terminate();
    }
    sl.store(2);
    if (sl.load() != 2) {
      std::terminate();
    }
  }

  // Concurrent fuzz tests (torn-read + monotonicity)
  const std::size_t hw = std::thread::hardware_concurrency();
  const std::size_t num_readers =
      std::min<std::size_t>(8, std::max<std::size_t>(2, hw));
  fuzz_test<Odd12>("Odd12", num_readers, 200000);
  fuzz_test<Data24>("Data24", num_readers, 200000);
  fuzz_test<Data128>("Data128", num_readers, 100000);

  return 0;
}
