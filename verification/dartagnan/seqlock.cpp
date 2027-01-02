// SPDX-License-Identifier: MIT
// Copyright Erik Rigtorp <erik@rigtorp.se>

#include <cassert>
#include <cstdint>
#include <pthread.h>
#include <rigtorp/Seqlock.h>

#ifndef SEQLOCK_WRITES
#define SEQLOCK_WRITES 2
#endif
#ifndef SEQLOCK_READS
#define SEQLOCK_READS 2
#endif

static constexpr std::uintptr_t kMask = 0x55AA55AAu;

struct Payload {
  std::uintptr_t a;
  std::uintptr_t b;
};

static rigtorp::Seqlock<Payload> sl;

static void *writer(void *) {
  for (std::uintptr_t i = 2; i <= 1 + SEQLOCK_WRITES; ++i) {
    sl.store({i, i ^ kMask});
  }
  return nullptr;
}

static void *reader(void *) {
  std::uintptr_t prev = 1;
  for (int r = 0; r < SEQLOCK_READS; ++r) {
    Payload d = sl.load();
    assert(d.a >= prev && d.a <= 1 + SEQLOCK_WRITES);
    assert(d.b == (d.a ^ kMask));
    prev = d.a;
  }
  return nullptr;
}

int main() {
  sl.store({1, 1 ^ kMask});

  pthread_t w;
  pthread_t r;
  pthread_create(&w, nullptr, writer, nullptr);
  pthread_create(&r, nullptr, reader, nullptr);
  pthread_join(w, nullptr);
  pthread_join(r, nullptr);

  Payload final_val = sl.load();
  assert(final_val.a == 1 + SEQLOCK_WRITES);
  assert(final_val.b == ((1 + SEQLOCK_WRITES) ^ kMask));
  return 0;
}
