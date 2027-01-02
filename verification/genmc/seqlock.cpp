// SPDX-License-Identifier: MIT
// Copyright Erik Rigtorp <erik@rigtorp.se>

#include <cassert>
#include <cstdint>
#include <genmc.h>
#include <rigtorp/Seqlock.h>

#ifndef SEQLOCK_WRITES
#define SEQLOCK_WRITES 2
#endif
#ifndef SEQLOCK_READERS
#define SEQLOCK_READERS 2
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
  Payload init = sl.load();
  assert(init.a == 0 && init.b == 0);

  sl.store({1, 1 ^ kMask});
  Payload primed = sl.load();
  assert(primed.a == 1 && primed.b == (1 ^ kMask));

  auto w = __VERIFIER_spawn(writer, nullptr);
  decltype(w) readers[SEQLOCK_READERS];
  for (int i = 0; i < SEQLOCK_READERS; ++i) {
    readers[i] = __VERIFIER_spawn(reader, nullptr);
  }

  __VERIFIER_join(w);
  for (int i = 0; i < SEQLOCK_READERS; ++i) {
    __VERIFIER_join(readers[i]);
  }

  Payload final_val = sl.load();
  assert(final_val.a == 1 + SEQLOCK_WRITES);
  assert(final_val.b == ((1 + SEQLOCK_WRITES) ^ kMask));
  return 0;
}
