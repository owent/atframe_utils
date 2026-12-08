// Copyright 2026 atframework

#include <distributed_system/wal_object.h>
#include <random/random_generator.h>
#include <time/jiffies_timer.h>
#include <time/time_utility.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <vector>

#include "frame/test_macros.h"

enum class stress_wal_action {
  kAppend = 0,
  kMergeable,
};

namespace std {
template <>
struct hash<stress_wal_action> {
  std::size_t operator()(stress_wal_action a) const noexcept { return std::hash<int>()(static_cast<int>(a)); }
};
}  // namespace std

namespace {

struct stress_wal_log {
  atfw::util::distributed_system::wal_time_point timepoint;
  int64_t log_key;
  stress_wal_action action;
  size_t hash_code;
  int64_t payload;

  stress_wal_log()
      : timepoint(std::chrono::system_clock::from_time_t(0)),
        log_key(0),
        action(stress_wal_action::kAppend),
        hash_code(0),
        payload(0) {}
};

struct stress_wal_storage {
  std::vector<stress_wal_log> logs;
  int64_t checksum;

  stress_wal_storage() : checksum(0) {}
};

struct stress_wal_action_getter {
  stress_wal_action operator()(const stress_wal_log &log) const { return log.action; }
};

struct stress_wal_context {};

struct stress_wal_private {
  stress_wal_storage *storage;
  int64_t *key_alloc;
  size_t *applied_count;
  size_t *removed_count;

  stress_wal_private() : storage(nullptr), key_alloc(nullptr), applied_count(nullptr), removed_count(nullptr) {}
  stress_wal_private(stress_wal_storage *s, int64_t *ka, size_t *ac, size_t *rc)
      : storage(s), key_alloc(ka), applied_count(ac), removed_count(rc) {}
};

using stress_wal_log_operator =
    atfw::util::distributed_system::wal_log_operator<int64_t, stress_wal_log, stress_wal_action_getter>;
using stress_wal_object = atfw::util::distributed_system::wal_object<stress_wal_storage, stress_wal_log_operator,
                                                                     stress_wal_context, stress_wal_private>;

static size_t stress_wal_hash_step(size_t prev, int64_t key) {
  size_t h = std::hash<int64_t>()(key + static_cast<int64_t>(prev * 131u));
  return 0 == h ? 1u : h;
}

static stress_wal_object::vtable_pointer make_stress_wal_vtable() {
  using wal_result_code = atfw::util::distributed_system::wal_result_code;
  stress_wal_object::vtable_pointer vt = stress_wal_log_operator::make_strong<stress_wal_object::vtable_type>();

  vt->load = [](stress_wal_object &wal, const stress_wal_object::storage_type &from,
                stress_wal_object::callback_param_type) -> wal_result_code {
    *wal.get_private_data().storage = from;
    std::vector<stress_wal_object::log_pointer> items;
    items.reserve(from.logs.size());
    for (size_t i = 0; i < from.logs.size(); ++i) {
      items.push_back(stress_wal_log_operator::make_strong<stress_wal_log>(from.logs[i]));
    }
    wal.assign_logs(items.begin(), items.end());
    if (!from.logs.empty()) {
      wal.set_last_removed_key(from.logs.front().log_key - 1);
    }
    return wal_result_code::kOk;
  };

  vt->dump = [](const stress_wal_object &wal, stress_wal_object::storage_type &to,
                stress_wal_object::callback_param_type) -> wal_result_code {
    to = *wal.get_private_data().storage;
    to.logs.clear();
    const stress_wal_object::log_container_type &all = wal.get_all_logs();
    to.logs.reserve(all.size());
    for (stress_wal_object::log_container_type::const_iterator it = all.begin(); it != all.end(); ++it) {
      to.logs.push_back(**it);
    }
    return wal_result_code::kOk;
  };

  vt->get_meta = [](const stress_wal_object &, const stress_wal_log &log) -> stress_wal_object::meta_result_type {
    return stress_wal_object::meta_result_type::make_success(log.timepoint, log.log_key, log.action);
  };

  vt->set_meta = [](const stress_wal_object &, stress_wal_log &log, const stress_wal_object::meta_type &meta) {
    log.timepoint = meta.timepoint;
    log.log_key = meta.log_key;
    log.action = meta.action_case;
  };

  vt->merge_log = [](const stress_wal_object &, stress_wal_object::callback_param_type, stress_wal_log &to,
                     const stress_wal_log &from) { to.payload += from.payload; };

  vt->get_log_key = [](const stress_wal_object &, const stress_wal_log &log) -> int64_t { return log.log_key; };

  vt->allocate_log_key = [](stress_wal_object &wal, const stress_wal_log &,
                            stress_wal_object::callback_param_type) -> stress_wal_object::log_key_result_type {
    return stress_wal_object::log_key_result_type::make_success(++(*wal.get_private_data().key_alloc));
  };

  vt->get_hash_code = [](const stress_wal_object &, const stress_wal_log &log) -> size_t { return log.hash_code; };
  vt->set_hash_code = [](const stress_wal_object &, stress_wal_log &log, size_t hash_code) {
    log.hash_code = hash_code;
  };
  vt->calculate_hash_code = [](const stress_wal_object &, size_t prev_hash, const stress_wal_log &log) -> size_t {
    return stress_wal_hash_step(prev_hash, log.log_key);
  };

  vt->on_log_removed = [](stress_wal_object &wal, const stress_wal_object::log_pointer &) {
    ++(*wal.get_private_data().removed_count);
  };

  vt->default_delegate.action = [](stress_wal_object &wal, const stress_wal_log &log,
                                   stress_wal_object::callback_param_type) -> wal_result_code {
    wal.get_private_data().storage->checksum += log.payload;
    ++(*wal.get_private_data().applied_count);
    return wal_result_code::kOk;
  };

  return vt;
}

}  // namespace

CASE_TEST(stress_time_and_wal, jiffies_timer_multi_wheel_churn) {
  using stress_timer_t = atfw::util::time::jiffies_timer<6, 3, 4>;

  atfw::util::random::xoshiro256_starstar rng;
  rng.init_seed(0x71AE2026ULL);

  stress_timer_t wheel;
  const time_t start_tick = 10000;
  CASE_EXPECT_EQ(stress_timer_t::error_type_t::EN_JTET_SUCCESS, wheel.init(start_tick));

  const time_t max_dist = wheel.get_max_tick_distance();
  size_t total_scheduled = 0;
  size_t total_fired = 0;
  size_t total_canceled = 0;
  size_t rearmed_count = 0;

  std::vector<stress_timer_t::timer_wptr_t> active_watchers;
  active_watchers.reserve(12000u);

  // Schedule 10,000 timers across all 4 wheel levels, including some that re-arm once on firing.
  for (size_t i = 0; i < 10000u; ++i) {
    time_t delta = 0;
    const uint32_t bucket = static_cast<uint32_t>(i % 4u);
    if (bucket == 0u) {
      delta = static_cast<time_t>(rng.random() % 64u);
    } else if (bucket == 1u) {
      delta = static_cast<time_t>(64u + (rng.random() % 448u));
    } else if (bucket == 2u) {
      delta = static_cast<time_t>(512u + (rng.random() % 3584u));
    } else {
      delta = static_cast<time_t>(4096u + (rng.random() % static_cast<uint64_t>(max_dist - 4096)));
    }

    const bool should_rearm = (i % 10u) == 0u;
    stress_timer_t::timer_wptr_t watcher;
    int rc = wheel.add_timer(
        delta,
        [&, should_rearm](time_t, const stress_timer_t::timer_t &) {
          ++total_fired;
          if (should_rearm) {
            ++rearmed_count;
            ++total_scheduled;
            int inner_rc =
                wheel.add_timer(17, [&](time_t, const stress_timer_t::timer_t &) { ++total_fired; }, nullptr);
            CASE_EXPECT_EQ(stress_timer_t::error_type_t::EN_JTET_SUCCESS, inner_rc);
          }
        },
        nullptr, &watcher);
    CASE_EXPECT_EQ(stress_timer_t::error_type_t::EN_JTET_SUCCESS, rc);
    ++total_scheduled;
    active_watchers.push_back(watcher);
  }

  // Cancel 20% of scheduled timers (offset 1 so i % 10 == 0 re-arm timers still fire).
  for (size_t i = 1; i < active_watchers.size(); i += 5u) {
    stress_timer_t::timer_ptr_t locked = active_watchers[i].lock();
    if (locked) {
      stress_timer_t::remove_timer(*locked);
      ++total_canceled;
    }
  }

  // Advance clock across the entire wheel range + re-arm horizon in irregular steps.
  time_t now = start_tick;
  const time_t end_tick = start_tick + max_dist + 256;
  while (now < end_tick) {
    const time_t step = 1 + static_cast<time_t>(rng.random() % 37u);
    now += step;
    wheel.tick(now);
  }

  CASE_EXPECT_EQ(0u, wheel.size());
  CASE_EXPECT_EQ(total_scheduled, total_fired + total_canceled);
  CASE_EXPECT_GT(rearmed_count, 0u);
  CASE_MSG_INFO() << "stress_time_and_wal jiffies_timer: scheduled=" << total_scheduled << ", fired=" << total_fired
                  << ", canceled=" << total_canceled << ", rearmed=" << rearmed_count << std::endl;
}

CASE_TEST(stress_time_and_wal, wal_object_high_volume_gc_and_replay) {
  using wal_result_code = atfw::util::distributed_system::wal_result_code;

  stress_wal_object::configure_pointer conf = stress_wal_log_operator::make_strong<stress_wal_object::configure_type>();
  stress_wal_object::default_configure(*conf);
  conf->gc_expire_duration = std::chrono::seconds(60);
  conf->max_log_size = 256u;
  conf->gc_log_size = 128u;

  stress_wal_object::vtable_pointer vt = make_stress_wal_vtable();

  stress_wal_storage primary_storage;
  int64_t key_alloc = 0;
  size_t applied_count = 0;
  size_t removed_count = 0;
  stress_wal_private priv(&primary_storage, &key_alloc, &applied_count, &removed_count);

  auto wal = stress_wal_object::create(vt, conf, priv);
  CASE_EXPECT_TRUE(static_cast<bool>(wal));

  stress_wal_context ctx;
  const atfw::util::distributed_system::wal_time_point base_tp = std::chrono::system_clock::from_time_t(1700000000);
  int64_t expected_checksum = 0;

  // Append 4,000 logs with periodic time advancement and GC truncation.
  for (int i = 1; i <= 4000; ++i) {
    const atfw::util::distributed_system::wal_time_point tp = base_tp + std::chrono::seconds(i / 4);
    stress_wal_object::log_pointer entry = wal->allocate_log(tp, stress_wal_action::kAppend, ctx);
    CASE_EXPECT_TRUE(static_cast<bool>(entry));
    entry->payload = static_cast<int64_t>(i);
    expected_checksum += entry->payload;

    CASE_EXPECT_EQ(wal_result_code::kOk, wal->push_back(std::move(entry), ctx));

    if ((i % 200) == 0) {
      wal->gc(tp);
      CASE_EXPECT_LE(wal->get_all_logs().size(), conf->max_log_size);
    }
  }

  CASE_EXPECT_EQ(4000u, applied_count);
  CASE_EXPECT_EQ(expected_checksum, primary_storage.checksum);
  CASE_EXPECT_GT(removed_count, 0u);

  // Dump and reload into a second WAL object and verify log tail + hash continuity.
  stress_wal_storage snapshot;
  CASE_EXPECT_EQ(wal_result_code::kOk, wal->dump(snapshot, ctx));
  CASE_EXPECT_FALSE(snapshot.logs.empty());

  stress_wal_storage replica_storage;
  int64_t replica_key_alloc = key_alloc;
  size_t replica_applied = 0;
  size_t replica_removed = 0;
  stress_wal_private replica_priv(&replica_storage, &replica_key_alloc, &replica_applied, &replica_removed);
  auto replica = stress_wal_object::create(vt, conf, replica_priv);
  CASE_EXPECT_EQ(wal_result_code::kOk, replica->load(snapshot, ctx));
  CASE_EXPECT_EQ(wal->get_all_logs().size(), replica->get_all_logs().size());
  CASE_EXPECT_EQ(expected_checksum, replica_storage.checksum);

  // Append additional logs to replica after load to verify key & hash continuity.
  for (int i = 1; i <= 100; ++i) {
    const atfw::util::distributed_system::wal_time_point tp = base_tp + std::chrono::seconds(2000 + i);
    stress_wal_object::log_pointer entry = replica->allocate_log(tp, stress_wal_action::kAppend, ctx);
    entry->payload = static_cast<int64_t>(i);
    CASE_EXPECT_EQ(wal_result_code::kOk, replica->push_back(std::move(entry), ctx));
  }
  CASE_EXPECT_EQ(100u, replica_applied);
}
