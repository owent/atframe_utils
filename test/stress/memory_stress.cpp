// Copyright 2026 atframework

#include <mem_pool/lru_object_pool.h>
#include <memory/lru_map.h>
#include <memory/rc_ptr.h>
#include <random/random_generator.h>

#include <cstdint>
#include <list>
#include <string>
#include <unordered_map>
#include <vector>

#include "frame/test_macros.h"

namespace {

struct stress_rc_node : public atfw::util::memory::enable_shared_rc_from_this<stress_rc_node> {
  static int64_t live_count;

  uint64_t id;
  std::vector<atfw::util::memory::strong_rc_ptr<stress_rc_node> > children;
  atfw::util::memory::weak_rc_ptr<stress_rc_node> parent;

  explicit stress_rc_node(uint64_t node_id) : id(node_id) { ++live_count; }
  ~stress_rc_node() { --live_count; }
};

int64_t stress_rc_node::live_count = 0;

struct stress_pool_object {
  static int64_t live_count;
  uint64_t tag;
  std::string payload;

  explicit stress_pool_object(uint64_t t) : tag(t), payload(64u, static_cast<char>('a' + (t % 26u))) { ++live_count; }
  ~stress_pool_object() { --live_count; }
};

int64_t stress_pool_object::live_count = 0;

struct stress_pool_action : public atfw::util::mempool::lru_default_action<stress_pool_object> {
  using base_type = atfw::util::mempool::lru_default_action<stress_pool_object>;
  size_t push_count = 0;
  size_t pull_count = 0;
  size_t gc_count = 0;

  void push(stress_pool_object *) { ++push_count; }
  void pull(stress_pool_object *) { ++pull_count; }
  void gc(stress_pool_object *obj) {
    ++gc_count;
    base_type::gc(obj);
  }
};

template <class MapType>
static void run_lru_map_model_stress(uint64_t seed) {
  atfw::util::random::xoshiro256_starstar rng;
  rng.init_seed(seed);

  MapType dut;
  std::list<std::pair<uint32_t, uint64_t> > ref_order;
  std::unordered_map<uint32_t, std::list<std::pair<uint32_t, uint64_t> >::iterator> ref_index;

  const uint32_t key_space = 512u;
  const size_t max_entries = 128u;
  const int operations = 40000;

  for (int op = 0; op < operations; ++op) {
    const uint32_t action = static_cast<uint32_t>(rng.random() % 100u);
    const uint32_t key = static_cast<uint32_t>(rng.random() % key_space);

    if (action < 45u) {
      const uint64_t val = static_cast<uint64_t>(op) * 1315423911ULL;
      std::pair<typename MapType::iterator, bool> res = dut.insert_key_value(key, val);
      bool ref_inserted = false;
      if (ref_index.find(key) == ref_index.end()) {
        ref_order.push_back(std::make_pair(key, val));
        std::list<std::pair<uint32_t, uint64_t> >::iterator it = ref_order.end();
        --it;
        ref_index[key] = it;
        ref_inserted = true;
      }
      CASE_EXPECT_EQ(ref_inserted, res.second);

      while (dut.size() > max_entries) {
        CASE_EXPECT_EQ(ref_order.front().first, dut.front().first);
        dut.pop_front();
        ref_index.erase(ref_order.front().first);
        ref_order.pop_front();
      }
    } else if (action < 80u) {
      const bool update_visit = (action % 2u) == 0u;
      typename MapType::iterator dit = dut.find(key, update_visit);
      std::unordered_map<uint32_t, std::list<std::pair<uint32_t, uint64_t> >::iterator>::iterator rit =
          ref_index.find(key);
      if (rit == ref_index.end()) {
        CASE_EXPECT_TRUE(dit == dut.end());
      } else {
        CASE_EXPECT_TRUE(dit != dut.end());
        if (dit != dut.end()) {
          CASE_EXPECT_EQ(rit->second->second, *dit->second);
        }
        if (update_visit) {
          std::pair<uint32_t, uint64_t> moved = *rit->second;
          ref_order.erase(rit->second);
          ref_order.push_back(moved);
          std::list<std::pair<uint32_t, uint64_t> >::iterator tail = ref_order.end();
          --tail;
          rit->second = tail;
        }
      }
    } else if (action < 95u) {
      size_t erased_dut = dut.erase(key);
      size_t erased_ref = 0;
      std::unordered_map<uint32_t, std::list<std::pair<uint32_t, uint64_t> >::iterator>::iterator rit =
          ref_index.find(key);
      if (rit != ref_index.end()) {
        ref_order.erase(rit->second);
        ref_index.erase(rit);
        erased_ref = 1u;
      }
      CASE_EXPECT_EQ(erased_ref, erased_dut);
    } else if (!dut.empty()) {
      CASE_EXPECT_EQ(ref_order.back().first, dut.back().first);
      dut.pop_back();
      ref_index.erase(ref_order.back().first);
      ref_order.pop_back();
    }

    CASE_EXPECT_EQ(ref_order.size(), dut.size());
  }

  // Verify exact LRU iteration order matches the reference list.
  typename MapType::const_iterator dit = dut.cbegin();
  std::list<std::pair<uint32_t, uint64_t> >::const_iterator rit = ref_order.begin();
  while (dit != dut.cend() && rit != ref_order.end()) {
    CASE_EXPECT_EQ(rit->first, dit->first);
    CASE_EXPECT_EQ(rit->second, *dit->second);
    ++dit;
    ++rit;
  }
  CASE_EXPECT_TRUE(dit == dut.cend());
  CASE_EXPECT_TRUE(rit == ref_order.end());

  MapType copied(dut);
  CASE_EXPECT_EQ(dut.size(), copied.size());
  dut.clear();
  CASE_EXPECT_TRUE(dut.empty());
  CASE_EXPECT_EQ(ref_order.size(), copied.size());
}

}  // namespace

CASE_TEST(stress_memory, rc_ptr_graph_and_weak_churn) {
  stress_rc_node::live_count = 0;
  atfw::util::random::xoshiro256_starstar rng;
  rng.init_seed(0x2C9702026ULL);

  {
    const size_t slot_count = 256u;
    std::vector<atfw::util::memory::strong_rc_ptr<stress_rc_node> > strong_slots(slot_count);
    std::vector<atfw::util::memory::weak_rc_ptr<stress_rc_node> > weak_slots(slot_count);

    for (uint64_t step = 0; step < 30000u; ++step) {
      const size_t idx = static_cast<size_t>(rng.random() % slot_count);
      const size_t other = static_cast<size_t>(rng.random() % slot_count);
      const uint32_t op = static_cast<uint32_t>(rng.random() % 100u);

      if (op < 35u) {
        strong_slots[idx] = atfw::util::memory::make_strong_rc<stress_rc_node>(step);
        weak_slots[idx] = strong_slots[idx];
        atfw::util::memory::strong_rc_ptr<stress_rc_node> self_ref = strong_slots[idx]->shared_from_this();
        CASE_EXPECT_EQ(strong_slots[idx].get(), self_ref.get());
        CASE_EXPECT_GE(strong_slots[idx].use_count(), 2L);
      } else if (op < 55u) {
        // Attach DAG edges strictly from lower immutable node id to higher node id so swaps never form cycles.
        if (strong_slots[idx] && strong_slots[other] && strong_slots[idx]->id != strong_slots[other]->id) {
          size_t lo = strong_slots[idx]->id < strong_slots[other]->id ? idx : other;
          size_t hi = strong_slots[idx]->id < strong_slots[other]->id ? other : idx;
          if (strong_slots[lo]->children.size() < 4u) {
            strong_slots[lo]->children.push_back(strong_slots[hi]);
            strong_slots[hi]->parent = strong_slots[lo];
          }
        }
      } else if (op < 75u) {
        atfw::util::memory::strong_rc_ptr<stress_rc_node> locked = weak_slots[idx].lock();
        if (strong_slots[idx]) {
          CASE_EXPECT_TRUE(static_cast<bool>(locked));
        }
        if (locked) {
          atfw::util::memory::strong_rc_ptr<uint64_t> alias_ptr(locked, &locked->id);
          CASE_EXPECT_EQ(locked->id, *alias_ptr);
        }
      } else if (op < 90u) {
        strong_slots[idx].reset();
      } else {
        strong_slots[idx].swap(strong_slots[other]);
        weak_slots[idx].swap(weak_slots[other]);
      }
    }
  }

  CASE_EXPECT_EQ(0, stress_rc_node::live_count);
}

CASE_TEST(stress_memory, lru_map_high_churn_eviction) {
  run_lru_map_model_stress<atfw::util::memory::lru_map<uint32_t, uint64_t> >(0x120A120AULL);
  run_lru_map_model_stress<atfw::util::memory::lru_map<
      uint32_t, uint64_t, std::hash<uint32_t>, std::equal_to<uint32_t>,
      atfw::util::memory::lru_map_option<atfw::util::memory::compat_strong_ptr_mode::kStrongRc> > >(0x56789ABCULL);
}

CASE_TEST(stress_memory, lru_object_pool_gc_pressure) {
  stress_pool_object::live_count = 0;
  atfw::util::random::xoshiro256_starstar rng;
  rng.init_seed(0x9001BEEF2026ULL);

  size_t total_created = 0;
  size_t total_pulled_and_deleted = 0;
  size_t total_gc_reclaimed = 0;

  {
    using pool_t = atfw::util::mempool::lru_pool<uint32_t, stress_pool_object, stress_pool_action>;
    atfw::util::mempool::lru_pool_manager::ptr_t mgr = atfw::util::mempool::lru_pool_manager::create();
    mgr->set_item_max_bound(256u);
    mgr->set_proc_item_count(32u);

    pool_t pool_a;
    pool_t pool_b;
    pool_a.init(mgr);
    pool_b.init(mgr);

    for (uint64_t step = 0; step < 25000u; ++step) {
      pool_t &active_pool = (step % 2u == 0u) ? pool_a : pool_b;
      const uint32_t key = static_cast<uint32_t>(rng.random() % 64u);
      const uint32_t op = static_cast<uint32_t>(rng.random() % 100u);

      if (op < 55u) {
        stress_pool_object *obj = new stress_pool_object(step);
        ++total_created;
        if (!active_pool.push(key, obj)) {
          delete obj;
          ++total_pulled_and_deleted;
        }
      } else if (op < 90u) {
        stress_pool_object *obj = active_pool.pull(key);
        if (nullptr != obj) {
          CASE_EXPECT_EQ(64u, obj->payload.size());
          delete obj;
          ++total_pulled_and_deleted;
        }
      } else {
        total_gc_reclaimed += mgr->gc();
      }

      CASE_EXPECT_EQ(pool_a.size() + pool_b.size(), mgr->item_count().get());
    }

    total_gc_reclaimed += mgr->gc();
  }

  CASE_EXPECT_GT(total_created, 0u);
  CASE_EXPECT_EQ(0, stress_pool_object::live_count);
  CASE_MSG_INFO() << "stress_memory lru_object_pool: created=" << total_created
                  << ", pulled=" << total_pulled_and_deleted << ", gc_reclaimed=" << total_gc_reclaimed << std::endl;
}
