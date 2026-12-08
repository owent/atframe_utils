// Copyright 2026 atframework

#include <algorithm>
#include <atomic>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "common/file_system.h"
#include "frame/test_macros.h"
#include "string/ac_automation.h"

#if defined(_MSC_VER) && _MSC_VER >= 1900
#  define U8_LITERALS(x) (const char *)(u8##x)
#elif defined(__clang__)
// apple clang
#  if defined(__apple_build_version__)
#    if ((__clang_major__ * 100) + __clang_minor__) >= 600
#      define U8_LITERALS(x) (const char *)(u8##x)
#    endif
#  else
// clang
#    if ((__clang_major__ * 100) + __clang_minor__) >= 306
#      define U8_LITERALS(x) (const char *)(u8##x)
#    endif
#  endif
#elif defined(__GNUC__) && (__GNUC__ * 100 + __GNUC_MINOR__) >= 600
#  define U8_LITERALS(x) (const char *)(u8##x)
#endif

#ifndef U8_LITERALS
#  define U8_LITERALS(x) x
#endif

CASE_TEST(ac_automation, skip_all_byte_values) {
  atfw::util::string::detail::actrie_skip_charset<char, sizeof(char)> skips;
  static constexpr size_t kByteValues = 256;
  for (size_t code = 0; code < kByteValues; ++code) {
    char byte = static_cast<char>(static_cast<unsigned char>(code));
    CASE_EXPECT_FALSE(skips.test(byte));
    skips.set(byte);
    CASE_EXPECT_TRUE(skips.test(byte));
  }
  for (size_t code = 0; code < kByteValues; ++code) {
    char byte = static_cast<char>(static_cast<unsigned char>(code));
    CASE_EXPECT_TRUE(skips.test(byte));
    skips.unset(byte);
    CASE_EXPECT_FALSE(skips.test(byte));
  }
}

CASE_TEST(ac_automation, basic) {
  atfw::util::string::ac_automation<> actree;

  actree.insert_keyword("acd");
  actree.insert_keyword("aceb");
  actree.insert_keyword("bef");
  actree.insert_keyword("cef");
  actree.insert_keyword("ef");

  atfw::util::string::ac_automation<>::value_type res = actree.match("acefcabefefefcevfefbc");

  CASE_EXPECT_EQ(5, res.size());
  if (!res.empty()) {
    CASE_EXPECT_EQ(1, res[0].start);
    CASE_EXPECT_EQ(3, res[0].length);

    CASE_EXPECT_EQ(6, res[1].start);
    CASE_EXPECT_EQ(3, res[1].length);
    CASE_EXPECT_EQ('b', res[1].keyword->at(0));
  }

  // dump/load
  std::stringstream dumped_data;
  actree.dump(dumped_data);
}

CASE_TEST(ac_automation, failed) {
  atfw::util::string::ac_automation<> actree;

  actree.insert_keyword("acd");
  actree.insert_keyword("aceb");
  actree.insert_keyword("bef");
  actree.insert_keyword("cef");
  actree.insert_keyword("ef");

  atfw::util::string::ac_automation<>::value_type res = actree.match("lolololnmmnmuiyt");

  CASE_EXPECT_EQ(0, res.size());
}

CASE_TEST(ac_automation, skip_space) {
  atfw::util::string::ac_automation<> actree;

  actree.insert_keyword("acd");
  actree.insert_keyword("aceb");
  actree.insert_keyword("bef");
  actree.insert_keyword("cef");
  actree.insert_keyword("ef");
  actree.set_skip(' ');

  atfw::util::string::ac_automation<>::value_type res = actree.match("ac  efca   b   e f efefcevfefbc");

  CASE_EXPECT_EQ(5, res.size());
  if (!res.empty()) {
    CASE_EXPECT_EQ(1, res[0].start);
    CASE_EXPECT_EQ(5, res[0].length);

    CASE_EXPECT_EQ(11, res[1].start);
    CASE_EXPECT_EQ(7, res[1].length);
    CASE_EXPECT_EQ('b', res[1].keyword->at(0));
  }
}

CASE_TEST(ac_automation, match_char) {
  atfw::util::string::ac_automation<> actree;

  actree.insert_keyword("a");

  atfw::util::string::ac_automation<>::value_type res = actree.match(" aaa");

  CASE_EXPECT_EQ(3, res.size());

  res = actree.match("a");
  CASE_EXPECT_EQ(1, res.size());

  res = actree.match("b");
  CASE_EXPECT_EQ(0, res.size());

  res = actree.match("");
  CASE_EXPECT_EQ(0, res.size());
}

CASE_TEST(ac_automation, copies_and_results_own_their_data) {
  atfw::util::string::ac_automation<> original;
  original.set_nocase(true);
  original.insert_keyword("Alpha");
  auto copy = original;
  atfw::util::string::ac_automation<> assigned;
  assigned = original;
  copy.insert_keyword("Alpine");
  assigned.insert_keyword("Alphabet");

  CASE_EXPECT_TRUE(original.match("alpine").empty());
  CASE_EXPECT_EQ(1, copy.match("alpine").size());
  CASE_EXPECT_TRUE(assigned.match("alpine").empty());
  auto matches = original.match("ALPHA");
  CASE_EXPECT_EQ(1, matches.size());
  if (matches.empty()) {
    return;
  }
  original.insert_keyword("ALPHA");
  original.reset();
  CASE_EXPECT_EQ(std::string("Alpha"), *matches.front().keyword);
  CASE_EXPECT_EQ(0, matches.front().start);
  CASE_EXPECT_EQ(5, matches.front().length);
}

CASE_TEST(ac_automation, iterative_scan_preserves_skipped_match_range) {
  atfw::util::string::ac_automation<> dictionary;
  constexpr size_t kLength = 16384;
  std::string keyword(kLength, 'A');
  keyword.push_back('B');
  dictionary.set_nocase(true);
  dictionary.set_skip(' ');
  dictionary.insert_keyword(keyword);
  std::string input = "?" + std::string(kLength, 'a') + std::string(kLength, ' ') + "b";
  auto matches = dictionary.match(input);
  CASE_EXPECT_EQ(1, matches.size());
  if (!matches.empty()) {
    CASE_EXPECT_EQ(1, matches.front().start);
    CASE_EXPECT_EQ(input.size() - 1, matches.front().length);
    CASE_EXPECT_EQ(keyword, *matches.front().keyword);
  }
}

CASE_TEST(ac_automation, load_honors_budget_and_leaves_following_dictionary) {
  using automation_t = atfw::util::string::ac_automation<>;
  automation_t source;
  source.insert_keyword("cat");
  std::stringstream image;
  source.dump(image);
  const std::string bytes = image.str();

  automation_t restored;
  restored.insert_keyword("old");
  automation_t::load_options options;
  options.max_file_bytes = bytes.size() - 1;
  options.max_nodes = 4;
  CASE_EXPECT_FALSE(restored.load(image, options));
  CASE_EXPECT_EQ(1, restored.match("old").size());

  options.max_file_bytes = bytes.size();
  options.max_nodes = 3;
  std::stringstream nodes(bytes);
  CASE_EXPECT_FALSE(restored.load(nodes, options));
  CASE_EXPECT_EQ(1, restored.match("old").size());

  options.max_nodes = 4;
  std::stringstream combined(bytes + bytes);
  CASE_EXPECT_TRUE(restored.load(combined, options));
  CASE_EXPECT_TRUE(restored.load(combined, options));
  CASE_EXPECT_EQ(1, restored.match("cat").size());
}

CASE_TEST(ac_automation, prefix) {
  atfw::util::string::ac_automation<> actree;

  actree.insert_keyword("cb");
  actree.insert_keyword("abc");
  actree.insert_keyword("bc");
  actree.set_skip(' ');
  actree.set_skip('\n');

  atfw::util::string::ac_automation<>::value_type res = actree.match("ca b\ncd");

  CASE_EXPECT_EQ(1, res.size());
  if (!res.empty()) {
    CASE_EXPECT_EQ(1, res[0].start);
    CASE_EXPECT_EQ(5, res[0].length);
  }
}

CASE_TEST(ac_automation, skip) {
  atfw::util::string::ac_automation<> actree;

  actree.insert_keyword(U8_LITERALS("艹"));
  actree.insert_keyword(U8_LITERALS("测试脏字"));
  actree.insert_keyword(U8_LITERALS("试脏字"));
  actree.insert_keyword(U8_LITERALS("艹试脏"));
  actree.set_skip(' ');
  actree.set_skip('\t');
  actree.set_skip('\r');
  actree.set_skip('\n');

  std::string input = "小册老艹，我干死试测  试脏测  试脏\r\n字艹 试脏";
  atfw::util::string::ac_automation<>::value_type res = actree.match(input);

// CI may not support this encoding
#ifndef _MSC_VER
  CASE_EXPECT_EQ(3, res.size());
#endif

  std::stringstream ss;
  size_t in_idx = 0;
  for (size_t i = 0; i < res.size(); ++i) {
    ss.write(&input[in_idx], res[i].start - in_idx);
    ss << "**";
    in_idx = res[i].start + res[i].length;
  }

  if (in_idx < input.size()) {
    ss.write(&input[in_idx], input.size() - in_idx);
  }

  CASE_MSG_INFO() << "filter resault: " << ss.str() << std::endl;
}

CASE_TEST(ac_automation, dump_dot) {
  atfw::util::string::ac_automation<atfw::util::string::utf8_char_t> actree;

  actree.insert_keyword(U8_LITERALS("艹"));
  actree.insert_keyword(U8_LITERALS("测试脏字"));
  actree.insert_keyword(U8_LITERALS("试脏字"));
  actree.insert_keyword(U8_LITERALS("艹试脏"));
  actree.set_skip(' ');
  actree.set_skip('\t');
  actree.set_skip('\r');
  actree.set_skip('\n');

  const char *node_options[] = {"shape=box",     "fontname = \"SimHei\"", "labelfontname = \"SimHei\"",
                                "fontsize = 14", "labelfontsize = 14",    nullptr};

  const char *edge_options[] = {"fontname = \"SimHei\"", "labelfontname = \"SimHei\"", "fontsize = 14",
                                "labelfontsize = 14", nullptr};
  actree.dump_dot(std::cout, nullptr, node_options, edge_options);

  std::fstream fos;
  fos.open("ac_automation.dump_dot.txt", std::ios::out);
  actree.dump_dot(fos, nullptr, node_options, edge_options);
}

CASE_TEST(ac_automation, load_and_dump) {
  atfw::util::string::ac_automation<atfw::util::string::utf8_char_t> actree;

  if (false == atfw::util::file_system::is_exist("ac_automation.in.txt")) {
    return;
  }

  std::fstream fos, fis, fdot;
  fos.open("ac_automation.out.txt", std::ios::out);
  fis.open("ac_automation.in.txt");
  fdot.open("ac_automation.out.dot", std::ios::out);
  std::string line;
  while (std::getline(fis, line)) {
    if (!line.empty()) {
      actree.insert_keyword(line);
    }
  }

  const char *node_options[] = {"shape=box",     "fontname = \"SimHei\"", "labelfontname = \"SimHei\"",
                                "fontsize = 14", "labelfontsize = 14",    nullptr};
  const char *edge_options[] = {"fontname = \"SimHei\"", "labelfontname = \"SimHei\"", "fontsize = 14",
                                "labelfontsize = 14", nullptr};

  actree.dump(fos);
  actree.dump_dot(fdot, nullptr, node_options, edge_options);
}

namespace {
template <typename AC>
static void expect_matches_equal(AC &lhs, AC &rhs, const std::string &content) {
  typename AC::value_type lhs_res = lhs.match(content);
  typename AC::value_type rhs_res = rhs.match(content);
  CASE_EXPECT_EQ(lhs_res.size(), rhs_res.size());
  size_t count = lhs_res.size() < rhs_res.size() ? lhs_res.size() : rhs_res.size();
  for (size_t i = 0; i < count; ++i) {
    CASE_EXPECT_EQ(lhs_res[i].start, rhs_res[i].start);
    CASE_EXPECT_EQ(lhs_res[i].length, rhs_res[i].length);
    CASE_EXPECT_TRUE(nullptr != lhs_res[i].keyword && nullptr != rhs_res[i].keyword);
    if (nullptr != lhs_res[i].keyword && nullptr != rhs_res[i].keyword) {
      CASE_EXPECT_EQ(*lhs_res[i].keyword, *rhs_res[i].keyword);
    }
  }
}
}  // namespace

CASE_TEST(ac_automation, dump_load_roundtrip_all_bytes) {
  atfw::util::string::ac_automation<> origin;

  // Insert 2-byte keywords covering all 256 byte values (including 0x00, 0x09, 0x0A, 0x0D, 0x20 and 0x80..0xFF),
  // which also produces > 256 nodes so varint encoding exercises whitespace-valued bytes and multi-byte varints.
  std::string probe;
  for (size_t code = 0; code < 256; ++code) {
    std::string kw(2, '\0');
    kw[0] = static_cast<char>(static_cast<unsigned char>(code));
    kw[1] = static_cast<char>(static_cast<unsigned char>((code * 37 + 13) & 0xFF));
    origin.insert_keyword(kw);
    probe.append(kw);
    probe.push_back('!');
  }
  // Explicitly test whitespace and prefix/failure-link transitions.
  origin.insert_keyword(std::string("a\tb\nc\rd e", 9));
  origin.insert_keyword(std::string("b\nc", 3));
  origin.set_skip(static_cast<char>(0xFE));
  probe.append("xxa\t");
  probe.push_back(static_cast<char>(0xFE));
  probe.append("b\nc\rd eyy");

  std::stringstream dumped(std::ios::in | std::ios::out | std::ios::binary);
  origin.dump(dumped);

  atfw::util::string::ac_automation<> restored;
  CASE_EXPECT_FALSE(restored.is_inited());
  CASE_EXPECT_TRUE(restored.load(dumped));
  CASE_EXPECT_TRUE(restored.is_inited());
  CASE_EXPECT_FALSE(restored.is_nocase());

  expect_matches_equal(origin, restored, probe);
}

CASE_TEST(ac_automation, dump_load_nocase_and_reload_replaces_state) {
  atfw::util::string::ac_automation<> nocase_src;
  nocase_src.set_nocase(true);
  nocase_src.set_skip(' ');
  nocase_src.insert_keyword("BadWord");
  nocase_src.insert_keyword("AlphaBeta");

  std::stringstream nocase_dump(std::ios::in | std::ios::out | std::ios::binary);
  nocase_src.dump(nocase_dump);

  // Target already contains stale keywords/nodes before load().
  atfw::util::string::ac_automation<> target;
  target.insert_keyword("stale_one");
  target.insert_keyword("stale_two");
  target.insert_keyword("stale_three");
  CASE_EXPECT_EQ(1, target.match("stale_one").size());

  CASE_EXPECT_TRUE(target.load(nocase_dump));
  CASE_EXPECT_TRUE(target.is_inited());
  CASE_EXPECT_TRUE(target.is_nocase());
  CASE_EXPECT_EQ(0, target.match("stale_one").size());
  expect_matches_equal(nocase_src, target, "xx b a d w o r d yy ALPHABETA zz");

  // Hot-reload a case-sensitive dictionary without a "nocase" header line into the nocase instance.
  atfw::util::string::ac_automation<> sensitive_src;
  sensitive_src.insert_keyword("ExactOnly");
  std::stringstream sensitive_dump(std::ios::in | std::ios::out | std::ios::binary);
  sensitive_src.dump(sensitive_dump);

  CASE_EXPECT_TRUE(target.load(sensitive_dump));
  CASE_EXPECT_TRUE(target.is_inited());
  CASE_EXPECT_FALSE(target.is_nocase());
  CASE_EXPECT_EQ(0, target.match("badword").size());
  CASE_EXPECT_EQ(0, target.match("exactonly").size());
  CASE_EXPECT_EQ(0, target.match("Exact Only").size());
  CASE_EXPECT_EQ(1, target.match("ExactOnly").size());
  expect_matches_equal(sensitive_src, target, "ExactOnly exactonly BadWord");
}

CASE_TEST(ac_automation, dump_load_utf8_roundtrip) {
  atfw::util::string::ac_automation<atfw::util::string::utf8_char_t> origin;
  origin.insert_keyword(U8_LITERALS("艹"));
  origin.insert_keyword(U8_LITERALS("测试脏字"));
  origin.insert_keyword(U8_LITERALS("试脏字"));
  origin.insert_keyword(U8_LITERALS("艹试脏"));
  origin.set_skip(' ');
  origin.set_skip('\t');
  origin.set_skip('\r');
  origin.set_skip('\n');

  std::stringstream dumped(std::ios::in | std::ios::out | std::ios::binary);
  origin.dump(dumped);

  atfw::util::string::ac_automation<atfw::util::string::utf8_char_t> restored;
  restored.insert_keyword("stale_utf8");
  CASE_EXPECT_TRUE(restored.load(dumped));
  CASE_EXPECT_TRUE(restored.is_inited());

  std::string input = U8_LITERALS("小册老艹，我干死试测  试脏测  试脏\r\n字艹 试脏 stale_utf8");
  expect_matches_equal(origin, restored, input);
}

CASE_TEST(ac_automation, load_rejects_malformed_and_truncated_input) {
  atfw::util::string::ac_automation<> src;
  src.set_nocase(true);
  src.set_skip(' ');
  src.insert_keyword("abc");
  src.insert_keyword("bcd");
  src.insert_keyword("cde");

  std::stringstream valid_stream(std::ios::in | std::ios::out | std::ios::binary);
  src.dump(valid_stream);
  const std::string valid_bytes = valid_stream.str();
  CASE_EXPECT_GT(valid_bytes.size(), static_cast<size_t>(40));

  // Pre-populate target to verify failed load() calls never corrupt existing state.
  atfw::util::string::ac_automation<> target;
  target.insert_keyword("keepme");
  CASE_EXPECT_EQ(1, target.match("keepme").size());

  // 1. Every truncated prefix of a valid dump must be rejected.
  for (size_t cut = 0; cut < valid_bytes.size(); ++cut) {
    std::stringstream truncated(valid_bytes.substr(0, cut), std::ios::in | std::ios::binary);
    CASE_EXPECT_FALSE(target.load(truncated));
  }

  // 2. Malformed headers, overflows, and crafted huge counts must be rejected without OOM/hang.
  const std::string skip_zeros(32, '\0');
  const std::string bad_inputs[] = {
      "",
      "WRONGMAGIC 1\r\nnode 1\r\n\r\n" + skip_zeros,
      "ACAUTOMATION 4\r\nnode 1\r\n\r\n" + skip_zeros,
      "ACAUTOMATION abc\r\nnode 1\r\n\r\n" + skip_zeros,
      "ACAUTOMATION 99999999999\r\nnode 1\r\n\r\n" + skip_zeros,
      "ACAUTOMATION 1\r\nnocase 1\r\n",
      "ACAUTOMATION 1\r\nbadline 1\r\n\r\n" + skip_zeros,
      "ACAUTOMATION 1\r\nnode 0\r\n\r\n" + skip_zeros,
      "ACAUTOMATION 1\r\nnode 4294967295\r\n\r\n" + skip_zeros,
      "ACAUTOMATION 1\r\nnode 99999999999\r\n\r\n" + skip_zeros,
      "ACAUTOMATION 1\r\nnode 100000000\r\n\r\n" + skip_zeros,
      "ACAUTOMATION 1\r\nnode 1\r\nnot_blank\r\n" + skip_zeros,
      // Crafted huge matched_string length varint (0xFFFFFFFF -> 2^30 - 1) with no string payload.
      "ACAUTOMATION 1\r\nnode 1\r\n\r\n" + skip_zeros + std::string("\x00\x00\xFF\xFF\xFF\xFF", 6),
      // Mismatched node idx (node 0 reports idx = 1).
      "ACAUTOMATION 1\r\nnode 1\r\n\r\n" + skip_zeros + std::string("\x01\x00\x00\x00", 4),
      // Out-of-range failed_ index (failed_ = 5 >= node_count = 1).
      "ACAUTOMATION 1\r\nnode 1\r\n\r\n" + skip_zeros + std::string("\x00\x05\x00\x00", 4),
      // Out-of-range edge target (next_['a'] = 5 >= node_count = 1).
      "ACAUTOMATION 1\r\nnode 1\r\n\r\n" + skip_zeros +
          std::string("\x00\x00\x00\x01"
                      "a\x05",
                      6),
      // Root node with non-zero failed_ link (node[0].failed_ = 1).
      "ACAUTOMATION 1\r\nnode 2\r\n\r\n" + skip_zeros +
          std::string("\x00\x01\x00\x01"
                      "a\x01"
                      "\x01\x00\x00\x00",
                      10),
      // Root node marked as leaf with non-empty matched_string_ (would infinite-loop in match()).
      "ACAUTOMATION 1\r\nnode 1\r\n\r\n" + skip_zeros +
          std::string("\x00\x00\x01"
                      "x\x00",
                      5),
      // Self-loop failure link (node[1].failed_ = 1).
      "ACAUTOMATION 1\r\nnode 2\r\n\r\n" + skip_zeros +
          std::string("\x00\x00\x00\x01"
                      "a\x01"
                      "\x01\x01\x00\x00",
                      10),
      // Multi-node failure-link cycle (node[1].failed_ = 2, node[2].failed_ = 1).
      "ACAUTOMATION 1\r\nnode 3\r\n\r\n" + skip_zeros +
          std::string("\x00\x00\x00\x02"
                      "a\x01"
                      "b\x02"
                      "\x01\x02\x00\x00"
                      "\x02\x01\x00\x00",
                      16),
      // Failure-link lasso into a cycle (1 -> 2 -> 3 -> 2).
      "ACAUTOMATION 1\r\nnode 4\r\n\r\n" + skip_zeros +
          std::string("\x00\x00\x00\x01"
                      "a\x01"
                      "\x01\x02\x00\x01"
                      "b\x02"
                      "\x02\x03\x00\x01"
                      "c\x03"
                      "\x03\x02\x00\x00",
                      22),
      // Trie next_ edge cycle (0 -> 1 -> 2 -> 1).
      "ACAUTOMATION 1\r\nnode 3\r\n\r\n" + skip_zeros +
          std::string("\x00\x00\x00\x01"
                      "a\x01"
                      "\x01\x00\x00\x01"
                      "b\x02"
                      "\x02\x00\x00\x01"
                      "c\x01",
                      18),
      // Unreachable orphan node (node 1 not linked from root).
      "ACAUTOMATION 1\r\nnode 2\r\n\r\n" + skip_zeros +
          std::string("\x00\x00\x00\x00"
                      "\x01\x00\x00\x00",
                      8),
      // Duplicate next_ edge key on root ('a' -> 1, 'a' -> 2).
      "ACAUTOMATION 1\r\nnode 3\r\n\r\n" + skip_zeros +
          std::string("\x00\x00\x00\x02"
                      "a\x01"
                      "a\x02"
                      "\x01\x00\x00\x00"
                      "\x02\x00\x00\x00",
                      16),
  };
  for (size_t i = 0; i < sizeof(bad_inputs) / sizeof(bad_inputs[0]); ++i) {
    std::stringstream bad_stream(bad_inputs[i], std::ios::in | std::ios::binary);
    CASE_EXPECT_FALSE(target.load(bad_stream));
  }

  // Verify existing automaton survived all failed load attempts intact.
  CASE_EXPECT_FALSE(target.is_nocase());
  CASE_EXPECT_EQ(1, target.match("keepme").size());
  CASE_EXPECT_EQ(0, target.match("abc").size());

  // Valid minimal empty automaton (root node only) must still roundtrip cleanly.
  atfw::util::string::ac_automation<> empty_src;
  std::stringstream empty_dump(std::ios::in | std::ios::out | std::ios::binary);
  empty_src.dump(empty_dump);
  CASE_EXPECT_TRUE(target.load(empty_dump));
  CASE_EXPECT_TRUE(target.is_inited());
  CASE_EXPECT_EQ(0, target.match("keepme").size());
}

CASE_TEST(ac_automation, utf8_multibyte_does_not_alias_ascii) {
  atfw::util::string::ac_automation<atfw::util::string::utf8_char_t> actree;
  actree.insert_keyword(U8_LITERALS("艹"));
  actree.insert_keyword(U8_LITERALS("测试脏字"));

  // UTF-8 bytes of "艹" (0xE8 0x89 0xB9) masked with 0x7F become "h\t9"; pure ASCII must not match.
  CASE_EXPECT_EQ(0, actree.match("h\t9").size());

  std::stringstream dot;
  actree.dump_dot(dot);
  CASE_EXPECT_NE(std::string::npos, dot.str().find(std::string("label=\"") + U8_LITERALS("艹") + "\""));

  auto matches = actree.match(std::string("prefix") + U8_LITERALS("艹") + "suffix");
  CASE_EXPECT_EQ(1, matches.size());
  if (!matches.empty()) {
    CASE_EXPECT_EQ(6, matches[0].start);
    CASE_EXPECT_EQ(std::strlen(U8_LITERALS("艹")), matches[0].length);
    CASE_EXPECT_EQ(std::string(U8_LITERALS("艹")), *matches[0].keyword);
  }

  // Truncated trailing UTF-8 lead bytes in input must never read past end of buffer.
  std::string truncated_tail = "abc";
  truncated_tail.push_back(static_cast<char>(0xF0));
  CASE_EXPECT_EQ(0, actree.match(truncated_tail).size());

  std::string truncated_prefix;
  truncated_prefix.push_back(static_cast<char>(0xE8));
  truncated_prefix.push_back(static_cast<char>(0x89));
  CASE_EXPECT_EQ(0, actree.match(truncated_prefix).size());

  // Mixed ASCII + UTF-8 nocase matching and dump/load roundtrip.
  atfw::util::string::ac_automation<atfw::util::string::utf8_char_t> nocase_tree;
  nocase_tree.set_nocase(true);
  nocase_tree.insert_keyword(std::string("Test") + U8_LITERALS("艹") + "AbC");
  std::stringstream dumped(std::ios::in | std::ios::out | std::ios::binary);
  nocase_tree.dump(dumped);
  CASE_EXPECT_TRUE(static_cast<bool>(dumped));

  atfw::util::string::ac_automation<atfw::util::string::utf8_char_t> restored;
  CASE_EXPECT_TRUE(restored.load(dumped));
  auto mixed_matches = restored.match(std::string("xxtest") + U8_LITERALS("艹") + "abcyy");
  CASE_EXPECT_EQ(1, mixed_matches.size());
  if (!mixed_matches.empty()) {
    CASE_EXPECT_EQ(2, mixed_matches[0].start);
    CASE_EXPECT_EQ(std::string("Test") + U8_LITERALS("艹") + "AbC", *mixed_matches[0].keyword);
  }
}

CASE_TEST(ac_automation, load_enforces_skip_charset_limit_for_utf8) {
  using utf8_ac_t = atfw::util::string::ac_automation<atfw::util::string::utf8_char_t>;
  utf8_ac_t origin;
  origin.insert_keyword(U8_LITERALS("测试脏字"));
  origin.set_skip(' ');
  origin.set_skip('\t');
  origin.set_skip('\r');
  origin.set_skip('\n');
  origin.set_skip(atfw::util::string::utf8_char_t(U8_LITERALS("，")));

  std::stringstream dumped(std::ios::in | std::ios::out | std::ios::binary);
  origin.dump(dumped);
  const std::string bytes = dumped.str();

  utf8_ac_t target;
  target.insert_keyword("keep");

  utf8_ac_t::load_options tight_options;
  tight_options.max_skip_chars = 4;
  std::stringstream rejected(bytes, std::ios::in | std::ios::binary);
  CASE_EXPECT_FALSE(target.load(rejected, tight_options));
  CASE_EXPECT_EQ(1, target.match("keep").size());

  utf8_ac_t::load_options exact_options;
  exact_options.max_skip_chars = 5;
  std::stringstream accepted(bytes, std::ios::in | std::ios::binary);
  CASE_EXPECT_TRUE(target.load(accepted, exact_options));
  CASE_EXPECT_EQ(0, target.match("keep").size());
  auto matches = target.match(std::string(U8_LITERALS("测")) + U8_LITERALS("，") + U8_LITERALS("试脏字"));
  CASE_EXPECT_EQ(1, matches.size());
}

CASE_TEST(ac_automation, depth_one_failure_link_matches_overlapping_suffix) {
  atfw::util::string::ac_automation<> actree;
  actree.insert_keyword("abc");
  actree.insert_keyword("bd");

  auto matches = actree.match("abd");
  CASE_EXPECT_EQ(1, matches.size());
  if (!matches.empty()) {
    CASE_EXPECT_EQ(1, matches[0].start);
    CASE_EXPECT_EQ(2, matches[0].length);
    CASE_EXPECT_EQ(std::string("bd"), *matches[0].keyword);
  }

  actree.set_skip(' ');
  auto skipped = actree.match("a bd");
  CASE_EXPECT_EQ(1, skipped.size());
  if (!skipped.empty()) {
    CASE_EXPECT_EQ(2, skipped[0].start);
    CASE_EXPECT_EQ(2, skipped[0].length);
    CASE_EXPECT_EQ(std::string("bd"), *skipped[0].keyword);
  }
}

CASE_TEST(ac_automation, concurrent_match_initializes_safely) {
  atfw::util::string::ac_automation<> actree;
  actree.insert_keyword("alpha");
  actree.insert_keyword("beta");
  actree.insert_keyword("gamma");
  CASE_EXPECT_FALSE(actree.is_inited());

  constexpr int kThreadCount = 4;
  std::atomic<int> ready{0};
  std::atomic<bool> go{false};
  std::atomic<int> passed{0};
  std::vector<std::thread> workers;
  workers.reserve(kThreadCount);
  for (int i = 0; i < kThreadCount; ++i) {
    workers.emplace_back([&] {
      ready.fetch_add(1, std::memory_order_release);
      while (!go.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      auto matches = actree.match("xx alpha yy beta zz gamma");
      if (3 == matches.size() && *matches[0].keyword == "alpha" && *matches[1].keyword == "beta" &&
          *matches[2].keyword == "gamma") {
        passed.fetch_add(1, std::memory_order_relaxed);
      }
    });
  }
  while (ready.load(std::memory_order_acquire) < kThreadCount) {
    std::this_thread::yield();
  }
  go.store(true, std::memory_order_release);
  for (auto &worker : workers) {
    worker.join();
  }
  CASE_EXPECT_TRUE(actree.is_inited());
  CASE_EXPECT_EQ(kThreadCount, passed.load(std::memory_order_relaxed));
}

CASE_TEST(ac_automation, varint_overflow_sets_stream_failbit) {
  std::stringstream out(std::ios::in | std::ios::out | std::ios::binary);
  CASE_EXPECT_FALSE(atfw::util::string::detail::try_write_varint(out, size_t{1} << 30U));
  CASE_EXPECT_TRUE(out.fail());
  CASE_EXPECT_TRUE(out.str().empty());
}
