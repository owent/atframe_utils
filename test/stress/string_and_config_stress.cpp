// Copyright 2026 atframework

#include <config/ini_loader.h>
#include <random/random_generator.h>
#include <string/ac_automation.h>
#include <string/ac_automation_v2.h>
#include <string/tquerystring.h>
#include <string/utf8_char_t.h>

#include <atomic>
#include <cstdint>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "frame/test_macros.h"

namespace {

static std::string make_random_bytes_string(atfw::util::random::xoshiro256_starstar &rng, size_t len) {
  std::string out(len, '\0');
  for (size_t i = 0; i < len; ++i) {
    out[i] = static_cast<char>(rng.random() & 0xFFu);
  }
  return out;
}

}  // namespace

CASE_TEST(stress_string_and_config, ac_automation_v1_concurrent_and_fuzz) {
  atfw::util::random::xoshiro256_starstar rng;
  rng.init_seed(0xAC012026ULL);

  // Build UTF-8 dictionary with skip characters and multi-byte keywords.
  atfw::util::string::ac_automation<> actree;
  actree.set_skip(' ');
  actree.set_skip('\t');
  actree.set_skip('-');

  std::vector<std::string> keywords;
  keywords.reserve(512u);
  keywords.push_back("\xe4\xb8\xad\xe6\x96\x87\xe6\xb5\x8b\xe8\xaf\x95");
  keywords.push_back("\xe6\x95\x8f\xe6\x84\x9f\xe8\xaf\x8d");
  keywords.push_back(
      "\xF0\x9F\x9A\x80"
      "rocket");
  for (int i = 0; i < 400; ++i) {
    std::string kw = "kw_" + std::to_string(i) + "_tail";
    keywords.push_back(kw);
  }
  for (size_t i = 0; i < keywords.size(); ++i) {
    actree.insert_keyword(keywords[i]);
  }

  // Concurrent lazy initialization + concurrent match across 4 threads.
  std::atomic<bool> start_flag(false);
  std::atomic<size_t> total_hits(0);
  std::vector<std::thread> workers;
  workers.reserve(4u);

  const std::string haystack =
      "prefix \xe4\xb8\xad \xe6\x96\x87-\xe6\xb5\x8b\t\xe8\xaf\x95 middle kw_42_tail kw_399_tail "
      "\xF0\x9F\x9A\x80-rocket \xe6\x95\x8f\xe6\x84\x9f\xe8\xaf\x8d suffix";

  for (int t = 0; t < 4; ++t) {
    workers.emplace_back([&]() {
      while (!start_flag.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      for (int iter = 0; iter < 500; ++iter) {
        atfw::util::string::ac_automation<>::value_type matches = actree.match(haystack);
        CASE_EXPECT_EQ(5u, matches.size());
        total_hits.fetch_add(matches.size(), std::memory_order_relaxed);
      }
    });
  }

  start_flag.store(true, std::memory_order_release);
  for (size_t i = 0; i < workers.size(); ++i) {
    workers[i].join();
  }
  CASE_EXPECT_EQ(4u * 500u * 5u, total_hits.load());

  // Dump & load roundtrip + mutated malformed stream fuzzing.
  std::stringstream dump_stream(std::ios::in | std::ios::out | std::ios::binary);
  actree.dump(dump_stream);
  CASE_EXPECT_TRUE(dump_stream.good());
  const std::string valid_dump = dump_stream.str();
  CASE_EXPECT_FALSE(valid_dump.empty());

  {
    atfw::util::string::ac_automation<> reloaded;
    std::istringstream in(valid_dump, std::ios::in | std::ios::binary);
    CASE_EXPECT_TRUE(reloaded.load(in));
    CASE_EXPECT_EQ(5u, reloaded.match(haystack).size());
  }

  for (int f = 0; f < 512; ++f) {
    std::string mutated;
    if ((f % 3) == 0) {
      mutated = make_random_bytes_string(rng, static_cast<size_t>(rng.random() % 256u));
    } else {
      mutated = valid_dump;
      const size_t cut = static_cast<size_t>(rng.random() % (mutated.size() + 1u));
      if ((f % 2) == 0 && cut < mutated.size()) {
        mutated.resize(cut);
      } else if (!mutated.empty()) {
        const size_t pos = static_cast<size_t>(rng.random() % mutated.size());
        mutated[pos] = static_cast<char>(mutated[pos] ^ static_cast<char>(1u + (rng.random() % 255u)));
      }
    }

    atfw::util::string::ac_automation<> fuzz_tree;
    atfw::util::string::ac_automation<>::load_options opts;
    opts.max_nodes = 4096u;
    opts.max_file_bytes = 65536u;
    opts.max_skip_chars = 64u;
    std::istringstream in(mutated, std::ios::in | std::ios::binary);
    if (fuzz_tree.load(in, opts)) {
      (void)fuzz_tree.match(haystack);
    }
  }
}

CASE_TEST(stress_string_and_config, ac_automation_v2_concurrent_and_fuzz) {
  using ac_v2 = atfw::util::string::ac_automation_v2;

  atfw::util::random::xoshiro256_starstar rng;
  rng.init_seed(0xAC022026ULL);

  ac_v2 dict;
  CASE_EXPECT_EQ(ac_v2::status::kOk, dict.set_nocase(true));
  const gsl::string_view skips[] = {" ", "\t", "_"};
  CASE_EXPECT_EQ(ac_v2::status::kOk, dict.set_skip(gsl::make_span(skips)));
  const ac_v2::replacement_rule rules[] = {
      {"\xe5\xa3\xb9", "\xe4\xb8\x80"},
      {"\xe8\xb4\xb0", "\xe4\xba\x8c"},
  };
  CASE_EXPECT_EQ(ac_v2::status::kOk, dict.set_replacements(gsl::make_span(rules)));

  for (int i = 0; i < 600; ++i) {
    std::string kw = "alpha" + std::to_string(i) + "beta";
    CASE_EXPECT_EQ(ac_v2::status::kOk, dict.insert_keyword(kw));
  }
  CASE_EXPECT_EQ(ac_v2::status::kOk, dict.insert_keyword("\xe4\xb8\x80\xe4\xba\x8c\xe4\xb8\x89"));
  CASE_EXPECT_EQ(ac_v2::status::kOk, dict.build());

  std::vector<unsigned char> image;
  CASE_EXPECT_EQ(ac_v2::status::kOk, dict.dump(image));
  CASE_EXPECT_FALSE(image.empty());

  ac_v2 loaded;
  CASE_EXPECT_EQ(ac_v2::status::kOk, loaded.load(gsl::make_span(image)));

  // Concurrent reads against shared copied immutable instances across 4 threads.
  const std::string query = "AL P_HA123BE TA  ALPHA599BETA \xe5\xa3\xb9 \xe8\xb4\xb0_\xe4\xb8\x89 noise alpha0beta end";

  std::atomic<bool> start_flag(false);
  std::atomic<size_t> total_matches(0);
  std::vector<std::thread> workers;
  workers.reserve(4u);

  for (int t = 0; t < 4; ++t) {
    ac_v2 thread_copy = loaded;
    workers.emplace_back([&, thread_copy]() {
      while (!start_flag.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      ac_v2::match_context scratch;
      std::vector<ac_v2::match_t> hits;
      for (int iter = 0; iter < 500; ++iter) {
        hits.clear();
        ac_v2::match_report report = thread_copy.match(query, hits, ac_v2::match_options(), &scratch);
        CASE_EXPECT_EQ(ac_v2::status::kOk, report.code);
        CASE_EXPECT_EQ(4u, hits.size());
        bool found = false;
        ac_v2::match_report contains_report = thread_copy.contains(query, found);
        CASE_EXPECT_EQ(ac_v2::status::kOk, contains_report.code);
        CASE_EXPECT_TRUE(found);
        total_matches.fetch_add(hits.size(), std::memory_order_relaxed);
      }
    });
  }

  start_flag.store(true, std::memory_order_release);
  for (size_t i = 0; i < workers.size(); ++i) {
    workers[i].join();
  }
  CASE_EXPECT_EQ(4u * 500u * 4u, total_matches.load());

  // Mutated binary images must be safely rejected without leaking or crashing.
  for (int f = 0; f < 512; ++f) {
    std::vector<unsigned char> mutated = image;
    if ((f % 4) == 0) {
      mutated.resize(static_cast<size_t>(rng.random() % mutated.size()));
    } else {
      const size_t pos = static_cast<size_t>(rng.random() % mutated.size());
      mutated[pos] ^= static_cast<unsigned char>(1u + (rng.random() % 255u));
    }
    ac_v2 fuzz_loaded;
    (void)fuzz_loaded.load(gsl::make_span(mutated));
  }
}

CASE_TEST(stress_string_and_config, utf8_tquerystring_and_ini_fuzz) {
  atfw::util::random::xoshiro256_starstar rng;
  rng.init_seed(0x07F814122026ULL);

  // Bounded UTF-8 parsing on random / truncated byte arrays.
  for (int i = 0; i < 4096; ++i) {
    const size_t len = static_cast<size_t>(rng.random() % 12u);
    std::string raw = make_random_bytes_string(rng, len);
    atfw::util::string::utf8_char_t ch(raw.data(), raw.size());
    CASE_EXPECT_GE(ch.length(), 1u);
    CASE_EXPECT_LE(ch.length(), 6u);
    for (size_t pad = raw.size(); pad < sizeof(ch.data); ++pad) {
      CASE_EXPECT_EQ('\0', ch.data[pad]);
    }
  }

  // tquerystring & URI encode/decode roundtrip + malformed fuzzing.
  for (int i = 0; i < 512; ++i) {
    std::string raw = make_random_bytes_string(rng, static_cast<size_t>(rng.random() % 128u));
    std::string enc = atfw::util::uri::encode_uri_component(raw.data(), raw.size());
    std::string dec = atfw::util::uri::decode_uri_component(enc.data(), enc.size());
    CASE_EXPECT_EQ(raw, dec);

    (void)atfw::util::uri::decode_uri_component(raw.data(), raw.size());
    (void)atfw::util::uri::decode_url(raw.data(), raw.size());

    atfw::util::tquerystring qs;
    CASE_EXPECT_TRUE(qs.decode("a=1&b=hello%20world&arr[]=x&arr[]=y&nested[k]=v"));
    std::string serialized;
    CASE_EXPECT_TRUE(qs.encode(serialized));
    CASE_EXPECT_FALSE(serialized.empty());

    atfw::util::tquerystring fuzz_qs;
    (void)fuzz_qs.decode(raw.data(), raw.size());
  }

  // Large multi-section INI parse + malformed INI fuzzing.
  std::ostringstream big_ini;
  for (int sec = 0; sec < 64; ++sec) {
    big_ini << "[section_" << sec << "]\n";
    for (int k = 0; k < 32; ++k) {
      big_ini << "key_" << k << " = " << (sec * 100 + k) << "\n";
    }
  }
  {
    atfw::util::config::ini_loader loader;
    std::istringstream in(big_ini.str());
    CASE_EXPECT_EQ(0, loader.load_stream(in));
    int val = 0;
    loader.dump_to("section_63.key_31", val);
    CASE_EXPECT_EQ(6331, val);
  }

  for (int f = 0; f < 256; ++f) {
    std::string fuzz_text = make_random_bytes_string(rng, static_cast<size_t>(rng.random() % 512u));
    atfw::util::config::ini_loader fuzz_loader;
    std::istringstream in(fuzz_text);
    (void)fuzz_loader.load_stream(in);
  }
}
