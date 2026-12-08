// Copyright 2026 atframework

#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>

#include "frame/test_macros.h"

#include "string/utf8_char_t.h"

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

CASE_TEST(utf8, length) {
  CASE_EXPECT_EQ(0, atfw::util::string::utf8_char_t::length(nullptr));
  CASE_EXPECT_EQ(1, atfw::util::string::utf8_char_t::length("o"));
  CASE_EXPECT_EQ(3, atfw::util::string::utf8_char_t::length(U8_LITERALS("欧")));
}

CASE_TEST(utf8, equal) {
  atfw::util::string::utf8_char_t a(U8_LITERALS("欧"));
  atfw::util::string::utf8_char_t b(U8_LITERALS("o"));
  atfw::util::string::utf8_char_t c(U8_LITERALS("o"));
  atfw::util::string::utf8_char_t d(nullptr);
  CASE_EXPECT_EQ(1, c.length());
  CASE_EXPECT_EQ(1, d.length());
  CASE_EXPECT_EQ(3, a.length());

  CASE_EXPECT_TRUE(a == a);
  CASE_EXPECT_TRUE(b == c);
  CASE_EXPECT_TRUE(d == d);
  CASE_EXPECT_FALSE(a == b);
  CASE_EXPECT_FALSE(c == d);
}

CASE_TEST(utf8, string_length) {
  CASE_EXPECT_EQ(2, atfw::util::string::utf8_char_t::utf8_string_length(U8_LITERALS("欧o")));
  CASE_EXPECT_EQ(0, atfw::util::string::utf8_char_t::utf8_string_length(""));
}

CASE_TEST(utf8, bounded_and_truncated_input) {
  // Single-char constructor must zero-initialize trailing storage bytes.
  atfw::util::string::utf8_char_t ascii('A');
  CASE_EXPECT_EQ(1, ascii.length());
  CASE_EXPECT_EQ('A', ascii[0]);
  for (size_t i = 1; i < sizeof(ascii.data); ++i) {
    CASE_EXPECT_EQ(0, ascii[i]);
  }

  // Heap-allocated 1-byte and 2-byte truncated UTF-8 lead buffers: must never read past end.
  std::string truncated_one(1, static_cast<char>(0xF0));
  atfw::util::string::utf8_char_t from_string(truncated_one);
  CASE_EXPECT_EQ(4, from_string.length());
  CASE_EXPECT_EQ(static_cast<char>(0xF0), from_string[0]);
  for (size_t i = 1; i < sizeof(from_string.data); ++i) {
    CASE_EXPECT_EQ(0, from_string[i]);
  }

  std::string truncated_two;
  truncated_two.push_back(static_cast<char>(0xF0));
  truncated_two.push_back(static_cast<char>(0x9F));
  atfw::util::string::utf8_char_t from_bounded(truncated_two.data(), truncated_two.size());
  CASE_EXPECT_EQ(4, from_bounded.length());
  CASE_EXPECT_EQ(static_cast<char>(0xF0), from_bounded[0]);
  CASE_EXPECT_EQ(static_cast<char>(0x9F), from_bounded[1]);
  CASE_EXPECT_EQ(0, from_bounded[2]);
  CASE_EXPECT_EQ(0, from_bounded[3]);

  const char cstr_truncated[2] = {static_cast<char>(0xE4), '\0'};
  atfw::util::string::utf8_char_t from_cstr(cstr_truncated);
  CASE_EXPECT_EQ(3, from_cstr.length());
  CASE_EXPECT_EQ(static_cast<char>(0xE4), from_cstr[0]);
  CASE_EXPECT_EQ(0, from_cstr[1]);
  CASE_EXPECT_EQ(0, from_cstr[2]);

  // Byte-stream roundtrip for multibyte UTF-8 and clean failure on truncated stream.
  atfw::util::string::utf8_char_t origin(U8_LITERALS("欧"));
  std::stringstream ss(std::ios::in | std::ios::out | std::ios::binary);
  ss << origin;
  atfw::util::string::utf8_char_t restored(static_cast<char>(0));
  CASE_EXPECT_TRUE(static_cast<bool>(ss >> restored));
  CASE_EXPECT_TRUE(origin == restored);

  std::stringstream short_stream(truncated_two, std::ios::in | std::ios::binary);
  atfw::util::string::utf8_char_t partial(static_cast<char>(0));
  CASE_EXPECT_FALSE(static_cast<bool>(short_stream >> partial));
}