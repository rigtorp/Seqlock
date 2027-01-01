/*
Copyright (c) 2018 Erik Rigtorp <erik@rigtorp.se>

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
 */

#pragma once

#include <atomic>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace rigtorp {

template <typename T> class Seqlock {
public:
  static_assert(std::is_trivially_copyable<T>::value,
                "T must satisfy is_trivially_copyable");
  static_assert(std::is_default_constructible<T>::value,
                "T must satisfy is_default_constructible");

  Seqlock() : seq_(0) {
    for (std::size_t i = 0; i < kNumWords; ++i) {
      data_[i].store(0, std::memory_order_relaxed);
    }
  }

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

  void store(const T &desired) noexcept {
    Word buf[kNumWords];
    buf[kNumWords - 1] = 0;
    std::memcpy(buf, &desired, sizeof(T));

    std::size_t seq0 = seq_.load(std::memory_order_relaxed);
    seq_.store(seq0 + 1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    for (std::size_t i = 0; i < kNumWords; ++i) {
      data_[i].store(buf[i], std::memory_order_relaxed);
    }
    seq_.store(seq0 + 2, std::memory_order_release);
  }

private:
  using Word = std::uintptr_t;
  static const std::size_t kNumWords =
      (sizeof(T) + sizeof(Word) - 1) / sizeof(Word);
  static const std::size_t kFalseSharingRange = 128;

  // Align to prevent false sharing with adjacent data
  alignas(kFalseSharingRange) std::atomic<Word> data_[kNumWords];
  std::atomic<std::size_t> seq_;
  // Padding to prevent false sharing with adjacent data
  char padding_[kFalseSharingRange -
                ((sizeof(data_) + sizeof(seq_)) % kFalseSharingRange)];
  static_assert(
      ((sizeof(data_) + sizeof(seq_) + sizeof(padding_)) %
       kFalseSharingRange) == 0,
      "sizeof(Seqlock<T>) should be a multiple of kFalseSharingRange");
};
}
