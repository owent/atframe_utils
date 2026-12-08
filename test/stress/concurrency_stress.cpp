// Copyright 2026 atframework

#include <data_structure/finite_state_machine.h>
#include <data_structure/lock_free_array.h>
#include <lock/atomic_int_type.h>
#include <lock/lock_holder.h>
#include <lock/seq_alloc.h>
#include <lock/spin_lock.h>
#include <lock/spin_rw_lock.h>
#include <nostd/mutex.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

#include "frame/test_macros.h"

CASE_TEST(stress_concurrency, spin_lock_multi_thread_contention) {
  static constexpr int kThreadCount = 4;
  static constexpr int kIterationsPerThread = 25000;
  static constexpr int64_t kInvariantSum = 1000000;

  atfw::util::lock::spin_lock lock_a;
  atfw::util::lock::spin_lock lock_b;
  int64_t balance_a = kInvariantSum;
  int64_t balance_b = 0;
  int64_t total_transfers = 0;

  std::atomic<bool> start_flag(false);
  std::vector<std::thread> workers;
  workers.reserve(static_cast<size_t>(kThreadCount));

  for (int t = 0; t < kThreadCount; ++t) {
    workers.emplace_back([&, t]() {
      while (!start_flag.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      for (int i = 0; i < kIterationsPerThread; ++i) {
        if ((i & 1) == 0) {
          atfw::util::nostd::scoped_lock<atfw::util::lock::spin_lock, atfw::util::lock::spin_lock> guard(lock_a,
                                                                                                         lock_b);
          const int64_t delta = (t % 2 == 0) ? 1 : -1;
          balance_a -= delta;
          balance_b += delta;
          ++total_transfers;
          CASE_EXPECT_EQ(kInvariantSum, balance_a + balance_b);
        } else {
          // Reverse argument order to stress deadlock avoidance in nostd::scoped_lock.
          atfw::util::nostd::scoped_lock<atfw::util::lock::spin_lock, atfw::util::lock::spin_lock> guard(lock_b,
                                                                                                         lock_a);
          const int64_t delta = (t % 2 == 0) ? -1 : 1;
          balance_a -= delta;
          balance_b += delta;
          ++total_transfers;
          CASE_EXPECT_EQ(kInvariantSum, balance_a + balance_b);
        }
      }
    });
  }

  start_flag.store(true, std::memory_order_release);
  for (size_t i = 0; i < workers.size(); ++i) {
    workers[i].join();
  }

  CASE_EXPECT_EQ(static_cast<int64_t>(kThreadCount) * kIterationsPerThread, total_transfers);
  CASE_EXPECT_EQ(kInvariantSum, balance_a + balance_b);
  CASE_EXPECT_FALSE(lock_a.is_locked());
  CASE_EXPECT_FALSE(lock_b.is_locked());
}

CASE_TEST(stress_concurrency, spin_rw_lock_multi_thread_rw_contention) {
  static constexpr int kReaderThreads = 4;
  static constexpr int kWriterThreads = 2;
  static constexpr int kWritesPerThread = 15000;
  static constexpr uint64_t kInvariantTotal = 0x1000000ULL;

  atfw::util::lock::spin_rw_lock rw_lock;
  uint64_t left_val = kInvariantTotal;
  uint64_t right_val = 0;
  uint64_t version = 0;

  std::atomic<bool> start_flag(false);
  std::atomic<int> writers_done(0);
  std::atomic<uint64_t> total_reads(0);
  std::atomic<uint64_t> torn_reads(0);

  std::vector<std::thread> readers;
  std::vector<std::thread> writers;
  readers.reserve(static_cast<size_t>(kReaderThreads));
  writers.reserve(static_cast<size_t>(kWriterThreads));

  for (int r = 0; r < kReaderThreads; ++r) {
    readers.emplace_back([&, r]() {
      while (!start_flag.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      uint64_t last_seen_version = 0;
      uint64_t local_reads = 0;
      while (writers_done.load(std::memory_order_acquire) < kWriterThreads || local_reads < 1000u) {
        if ((local_reads & 3u) == 0u) {
          if (!rw_lock.try_read_lock()) {
            std::this_thread::yield();
            continue;
          }
        } else {
          rw_lock.read_lock();
        }
        const uint64_t l = left_val;
        const uint64_t rv = right_val;
        const uint64_t v = version;
        rw_lock.read_unlock();

        if (l + rv != kInvariantTotal || v < last_seen_version) {
          torn_reads.fetch_add(1u, std::memory_order_relaxed);
        }
        last_seen_version = v;
        ++local_reads;
        if ((local_reads & 0x3FFu) == static_cast<uint64_t>(r)) {
          std::this_thread::yield();
        }
      }
      total_reads.fetch_add(local_reads, std::memory_order_relaxed);
    });
  }

  for (int w = 0; w < kWriterThreads; ++w) {
    writers.emplace_back([&]() {
      while (!start_flag.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      for (int i = 0; i < kWritesPerThread; ++i) {
        rw_lock.write_lock();
        ++version;
        left_val -= 1u;
        right_val += 1u;
        rw_lock.write_unlock();
      }
      writers_done.fetch_add(1, std::memory_order_release);
    });
  }

  start_flag.store(true, std::memory_order_release);
  for (size_t i = 0; i < writers.size(); ++i) {
    writers[i].join();
  }
  for (size_t i = 0; i < readers.size(); ++i) {
    readers[i].join();
  }

  CASE_EXPECT_EQ(0u, torn_reads.load());
  CASE_EXPECT_EQ(static_cast<uint64_t>(kWriterThreads) * static_cast<uint64_t>(kWritesPerThread), version);
  CASE_EXPECT_EQ(kInvariantTotal, left_val + right_val);
  CASE_EXPECT_GT(total_reads.load(), 0u);
  CASE_EXPECT_FALSE(rw_lock.is_read_locked());
  CASE_EXPECT_FALSE(rw_lock.is_write_locked());
}

CASE_TEST(stress_concurrency, seq_alloc_and_atomic_uniqueness) {
  static constexpr size_t kThreads = 4u;
  static constexpr size_t kPerThread = 20000u;

  atfw::util::lock::seq_alloc_u64 alloc;
  std::vector<std::vector<uint64_t> > per_thread_ids(kThreads);
  std::atomic<bool> start_flag(false);
  std::vector<std::thread> workers;
  workers.reserve(kThreads);

  for (size_t t = 0; t < kThreads; ++t) {
    per_thread_ids[t].reserve(kPerThread);
    workers.emplace_back([&, t]() {
      while (!start_flag.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      for (size_t i = 0; i < kPerThread; ++i) {
        per_thread_ids[t].push_back(alloc.inc());
      }
    });
  }

  start_flag.store(true, std::memory_order_release);
  for (size_t t = 0; t < kThreads; ++t) {
    workers[t].join();
  }

  std::vector<uint64_t> all_ids;
  all_ids.reserve(kThreads * kPerThread);
  for (size_t t = 0; t < kThreads; ++t) {
    all_ids.insert(all_ids.end(), per_thread_ids[t].begin(), per_thread_ids[t].end());
  }
  std::sort(all_ids.begin(), all_ids.end());

  CASE_EXPECT_EQ(kThreads * kPerThread, all_ids.size());
  CASE_EXPECT_EQ(kThreads * kPerThread, alloc.get());
  for (size_t i = 0; i < all_ids.size(); ++i) {
    CASE_EXPECT_EQ(static_cast<uint64_t>(i + 1u), all_ids[i]);
    if (all_ids[i] != static_cast<uint64_t>(i + 1u)) {
      break;
    }
  }
}

CASE_TEST(stress_concurrency, lock_free_array_and_fsm_churn) {
  // Single-producer / single-consumer ring wraparound stress using per-slot readiness flags.
  struct spsc_slot {
    std::atomic<uint64_t> seq;
    uint64_t payload;
    spsc_slot() : seq(0), payload(0) {}
  };

  static constexpr size_t kQueueCapacity = 256u;
  static constexpr uint64_t kItemCount = 100000ULL;

  atfw::util::ds::lock_free_array<spsc_slot, kQueueCapacity> queue;
  std::atomic<uint64_t> consumed_count(0);
  std::atomic<uint64_t> mismatch_count(0);

  std::thread producer([&]() {
    for (uint64_t i = 1; i <= kItemCount; ++i) {
      spsc_slot *slot = nullptr;
      while (nullptr == (slot = queue.push_back())) {
        std::this_thread::yield();
      }
      while (slot->seq.load(std::memory_order_acquire) != 0) {
        std::this_thread::yield();
      }
      slot->payload = i ^ 0x5A5A5A5A5A5A5A5AULL;
      slot->seq.store(i, std::memory_order_release);
    }
  });

  std::thread consumer([&]() {
    for (uint64_t expected = 1; expected <= kItemCount; ++expected) {
      spsc_slot *slot = nullptr;
      while (nullptr == (slot = queue.pop_front())) {
        std::this_thread::yield();
      }
      while (slot->seq.load(std::memory_order_acquire) == 0) {
        std::this_thread::yield();
      }
      const uint64_t got_seq = slot->seq.load(std::memory_order_acquire);
      const uint64_t got_payload = slot->payload;
      slot->seq.store(0, std::memory_order_release);
      if (got_seq != expected || got_payload != (expected ^ 0x5A5A5A5A5A5A5A5AULL)) {
        mismatch_count.fetch_add(1u, std::memory_order_relaxed);
      }
      consumed_count.fetch_add(1u, std::memory_order_relaxed);
    }
  });

  producer.join();
  consumer.join();

  CASE_EXPECT_EQ(kItemCount, consumed_count.load());
  CASE_EXPECT_EQ(0u, mismatch_count.load());
  CASE_EXPECT_TRUE(queue.empty());

  // Finite state machine high-frequency transition churn.
  atfw::util::ds::finite_state_machine<int, uint64_t *> fsm(0);
  uint64_t enter_hits = 0;
  uint64_t leave_hits = 0;
  uint64_t pair_hits = 0;

  for (int s = 0; s < 8; ++s) {
    fsm.add_enter_listener(s, [&](int, int, uint64_t *acc) {
      ++enter_hits;
      *acc += 1u;
    });
    fsm.add_leave_listener(s, [&](int, int, uint64_t *acc) {
      ++leave_hits;
      *acc += 1u;
    });
    fsm.add_listener(s, (s + 1) % 8, [&](int, int, uint64_t *acc) {
      ++pair_hits;
      *acc += 1u;
    });
  }

  uint64_t accumulator = 0;
  const int transitions = 40000;
  for (int i = 0; i < transitions; ++i) {
    const int next_state = (i + 1) % 8;
    CASE_EXPECT_TRUE(fsm.set_state(next_state, &accumulator));
    CASE_EXPECT_EQ(next_state, fsm.get_state());
  }

  CASE_EXPECT_EQ(static_cast<uint64_t>(transitions), enter_hits);
  CASE_EXPECT_EQ(static_cast<uint64_t>(transitions), leave_hits);
  CASE_EXPECT_EQ(static_cast<uint64_t>(transitions), pair_hits);
  CASE_EXPECT_EQ(static_cast<uint64_t>(transitions) * 3u, accumulator);
}
