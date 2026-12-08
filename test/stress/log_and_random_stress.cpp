// Copyright 2026 atframework

#include <cli/cmd_option.h>
#include <common/file_system.h>
#include <gsl/select-gsl.h>
#include <log/log_formatter.h>
#include <log/log_sink_file_backend.h>
#include <log/log_wrapper.h>
#include <random/random_generator.h>
#include <random/uuid_generator.h>
#include <time/time_utility.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <list>
#include <memory>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#include "frame/test_macros.h"

CASE_TEST(stress_log_and_random, log_wrapper_multi_thread_file_rotation) {
  atfw::util::time::time_utility::update();

  const std::string temp_dir = "stress_log_sink_tmp";
  CASE_EXPECT_TRUE(atfw::util::file_system::mkdir(temp_dir.c_str(), true));

  auto cleanup_guard = gsl::finally([&]() {
    std::list<std::string> files;
    atfw::util::file_system::scan_dir(
        temp_dir.c_str(), files,
        atfw::util::file_system::dir_opt_t::EN_DOT_TREG | atfw::util::file_system::dir_opt_t::EN_DOT_ABSP);
    for (std::list<std::string>::const_iterator it = files.begin(); it != files.end(); ++it) {
      atfw::util::file_system::remove(it->c_str());
    }
    atfw::util::file_system::remove(temp_dir.c_str());
  });

  {
    atfw::util::log::log_wrapper::ptr_t logger = atfw::util::log::log_wrapper::create_user_logger();
    CASE_EXPECT_TRUE(static_cast<bool>(logger));
    CASE_EXPECT_EQ(0, logger->init(atfw::util::log::log_level::kDebug));
    logger->set_prefix_format("[%L][%F %T.%f][%s:%n]: ");

    std::shared_ptr<atfw::util::log::log_sink_file_backend> file_sink =
        std::make_shared<atfw::util::log::log_sink_file_backend>(temp_dir + "/stress_%N.log");
    file_sink->set_max_file_size(4096u);
    file_sink->set_rotate_size(4u);
    file_sink->set_auto_flush(atfw::util::log::log_level::kError);

    std::atomic<size_t> sink_lines(0);
    logger->add_sink(
        [file_sink, &sink_lines](const atfw::util::log::log_wrapper::caller_info_t &caller,
                                 atfw::util::nostd::string_view content) {
          (*file_sink)(caller, content);
          sink_lines.fetch_add(1u, std::memory_order_relaxed);
        },
        atfw::util::log::log_level::kDebug, atfw::util::log::log_level::kFatal);

    static constexpr int kThreads = 4;
    static constexpr int kLinesPerThread = 500;
    std::atomic<bool> start_flag(false);
    std::vector<std::thread> workers;
    workers.reserve(static_cast<size_t>(kThreads));

    for (int t = 0; t < kThreads; ++t) {
      workers.emplace_back([&, t]() {
        while (!start_flag.load(std::memory_order_acquire)) {
          std::this_thread::yield();
        }
        atfw::util::log::log_wrapper::caller_info_t caller(atfw::util::log::log_level::kInfo, "INFO", __FILE__,
                                                           __LINE__, "stress_log_worker");
        for (int i = 0; i < kLinesPerThread; ++i) {
          logger->log(caller, "thread=%d seq=%d payload=stress-log-rotation-message-0123456789abcdef", t, i);
        }
      });
    }

    start_flag.store(true, std::memory_order_release);
    for (size_t i = 0; i < workers.size(); ++i) {
      workers[i].join();
    }

    CASE_EXPECT_EQ(static_cast<size_t>(kThreads * kLinesPerThread), sink_lines.load());
  }

  std::list<std::string> produced_files;
  atfw::util::file_system::scan_dir(temp_dir.c_str(), produced_files, atfw::util::file_system::dir_opt_t::EN_DOT_TREG);
  CASE_EXPECT_GT(produced_files.size(), 0u);
  CASE_EXPECT_LE(produced_files.size(), 4u);
}

CASE_TEST(stress_log_and_random, random_engines_and_uuid_stress) {
  // Exercise dump/load state determinism across all PRNG engine families.
  {
    atfw::util::random::mt19937 g1(0x11223344u);
    atfw::util::random::mt19937_64 g2(0x1122334455667788ULL);
    atfw::util::random::xoshiro256_starstar g3(0x8877665544332211ULL);
    atfw::util::random::taus88 g4(0x55667788u);

    for (int i = 0; i < 10000; ++i) {
      (void)g1.random();
      (void)g2.random();
      (void)g3.random();
      (void)g4.random();
    }

    std::vector<unsigned char> state1(g1.block_size(), 0);
    std::vector<unsigned char> state2(g2.block_size(), 0);
    std::vector<unsigned char> state3(g3.block_size(), 0);
    std::vector<unsigned char> state4(g4.block_size(), 0);
    CASE_EXPECT_TRUE(g1.dump(state1.data(), state1.size()));
    CASE_EXPECT_TRUE(g2.dump(state2.data(), state2.size()));
    CASE_EXPECT_TRUE(g3.dump(state3.data(), state3.size()));
    CASE_EXPECT_TRUE(g4.dump(state4.data(), state4.size()));

    std::vector<uint32_t> seq1(128u, 0);
    std::vector<uint64_t> seq2(128u, 0);
    std::vector<uint64_t> seq3(128u, 0);
    std::vector<uint32_t> seq4(128u, 0);
    for (size_t i = 0; i < 128u; ++i) {
      seq1[i] = g1.random();
      seq2[i] = g2.random();
      seq3[i] = g3.random();
      seq4[i] = g4.random();
    }

    CASE_EXPECT_TRUE(g1.load(state1.data(), state1.size()));
    CASE_EXPECT_TRUE(g2.load(state2.data(), state2.size()));
    CASE_EXPECT_TRUE(g3.load(state3.data(), state3.size()));
    CASE_EXPECT_TRUE(g4.load(state4.data(), state4.size()));
    for (size_t i = 0; i < 128u; ++i) {
      CASE_EXPECT_EQ(seq1[i], g1.random());
      CASE_EXPECT_EQ(seq2[i], g2.random());
      CASE_EXPECT_EQ(seq3[i], g3.random());
      CASE_EXPECT_EQ(seq4[i], g4.random());
    }
  }

#if (defined(ATFRAMEWORK_UTILS_ENABLE_LIBUUID) && ATFRAMEWORK_UTILS_ENABLE_LIBUUID) ||         \
    (defined(ATFRAMEWORK_UTILS_ENABLE_UUID_WINRPC) && ATFRAMEWORK_UTILS_ENABLE_UUID_WINRPC) || \
    (defined(ATFRAMEWORK_UTILS_ENABLE_UUID_INTERNAL_IMPLEMENT) && ATFRAMEWORK_UTILS_ENABLE_UUID_INTERNAL_IMPLEMENT)
  // Multi-thread UUID uniqueness stress.
  static constexpr size_t kThreads = 4u;
  static constexpr size_t kPerThread = 2000u;
  std::vector<std::vector<std::string> > thread_uuids(kThreads);
  std::atomic<bool> start_flag(false);
  std::vector<std::thread> workers;
  workers.reserve(kThreads);

  for (size_t t = 0; t < kThreads; ++t) {
    thread_uuids[t].reserve(kPerThread);
    workers.emplace_back([&, t]() {
      while (!start_flag.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      for (size_t i = 0; i < kPerThread; ++i) {
        std::string id = atfw::util::random::uuid_generator::generate_string_random();
        CASE_EXPECT_EQ(36u, id.size());
        thread_uuids[t].push_back(std::move(id));
      }
    });
  }

  start_flag.store(true, std::memory_order_release);
  for (size_t t = 0; t < kThreads; ++t) {
    workers[t].join();
  }

  std::unordered_set<std::string> unique_ids;
  unique_ids.reserve(kThreads * kPerThread);
  for (size_t t = 0; t < kThreads; ++t) {
    for (size_t i = 0; i < thread_uuids[t].size(); ++i) {
      unique_ids.insert(thread_uuids[t][i]);
    }
  }
  CASE_EXPECT_EQ(kThreads * kPerThread, unique_ids.size());
#endif
}

CASE_TEST(stress_log_and_random, cmd_option_parse_and_fuzz_stress) {
  atfw::util::random::xoshiro256_starstar rng;
  rng.init_seed(0xC0D02026ULL);

  atfw::util::cli::cmd_option::ptr_type root = atfw::util::cli::cmd_option::create();
  size_t hit_count = 0;
  int64_t sum_values = 0;
  root->bind_cmd("-n,--num", [&](atfw::util::cli::callback_param params) {
    ++hit_count;
    if (params.get_params_number() > 0u) {
      sum_values += params[0]->to_int64();
    }
  });
  root->bind_cmd("-s,--str", [&](atfw::util::cli::callback_param params) {
    ++hit_count;
    (void)params;
  });

  for (int i = 0; i < 2000; ++i) {
    std::string cmd = "-n " + std::to_string(i) + " --str \"hello \\\"world\\\" " + std::to_string(i) + "\"";
    root->start(cmd);
  }
  CASE_EXPECT_EQ(4000u, hit_count);
  CASE_EXPECT_EQ(static_cast<int64_t>(1999 * 2000 / 2), sum_values);

  // Randomized quotes, backslashes, and malformed command strings must never crash or leak.
  const char alphabet[] = "ab12 -\"'\\=,\t\n";
  for (int f = 0; f < 512; ++f) {
    const size_t len = static_cast<size_t>(rng.random() % 128u);
    std::string fuzz_cmd(len, ' ');
    for (size_t j = 0; j < len; ++j) {
      fuzz_cmd[j] = alphabet[static_cast<size_t>(rng.random() % (sizeof(alphabet) - 1u))];
    }
    root->start(fuzz_cmd);
  }
}
