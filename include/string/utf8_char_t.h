// Copyright 2026 atframework
//
// Created by owent on 2017-06-05

#pragma once

#include <assert.h>
#include <stdint.h>
#include <cstddef>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <type_traits>

#ifdef __cpp_impl_three_way_comparison
#  include <compare>
#endif

#include "common/string_oprs.h"
#include "nostd/string_view.h"

#include "config/atframe_utils_build_feature.h"

#if defined(__cpp_char8_t)
#  define ATFW_UTIL_MACRO_UTF8_LITERAL(__STRING_LITERAL_VALUE) (u8##__STRING_LITERAL_VALUE)
#  define ATFW_UTIL_MACRO_UTF8_TO_ZSTRING(__STRING_LITERAL_VALUE) \
    (reinterpret_cast<const char *>(ATFW_UTIL_MACRO_UTF8_LITERAL(__STRING_LITERAL_VALUE)))
#elif defined(_MSC_VER) && _MSC_VER >= 1900
#  define ATFW_UTIL_MACRO_UTF8_LITERAL(__STRING_LITERAL_VALUE) (u8##__STRING_LITERAL_VALUE)
#  define ATFW_UTIL_MACRO_UTF8_TO_ZSTRING(__STRING_LITERAL_VALUE) \
    (reinterpret_cast<const char *>(ATFW_UTIL_MACRO_UTF8_LITERAL(__STRING_LITERAL_VALUE)))
#elif defined(__clang__)
// apple clang
#  if defined(__apple_build_version__)
#    if ((__clang_major__ * 100) + __clang_minor__) >= 600
#      define ATFW_UTIL_MACRO_UTF8_LITERAL(__STRING_LITERAL_VALUE) (u8##__STRING_LITERAL_VALUE)
#      define ATFW_UTIL_MACRO_UTF8_TO_ZSTRING(__STRING_LITERAL_VALUE) \
        (reinterpret_cast<const char *>(ATFW_UTIL_MACRO_UTF8_LITERAL(__STRING_LITERAL_VALUE)))
#    endif
#  else
// clang
#    if ((__clang_major__ * 100) + __clang_minor__) >= 306
#      define ATFW_UTIL_MACRO_UTF8_LITERAL(__STRING_LITERAL_VALUE) (u8##__STRING_LITERAL_VALUE)
#      define ATFW_UTIL_MACRO_UTF8_TO_ZSTRING(__STRING_LITERAL_VALUE) \
        (reinterpret_cast<const char *>(ATFW_UTIL_MACRO_UTF8_LITERAL(__STRING_LITERAL_VALUE)))
#    endif
#  endif
#elif defined(__GNUC__) && (__GNUC__ * 100 + __GNUC_MINOR__) >= 600
#  define ATFW_UTIL_MACRO_UTF8_LITERAL(__STRING_LITERAL_VALUE) (u8##__STRING_LITERAL_VALUE)
#  define ATFW_UTIL_MACRO_UTF8_TO_ZSTRING(__STRING_LITERAL_VALUE) \
    (reinterpret_cast<const char *>(ATFW_UTIL_MACRO_UTF8_LITERAL(__STRING_LITERAL_VALUE)))
#endif

#ifndef ATFW_UTIL_MACRO_UTF8_LITERAL
#  define ATFW_UTIL_MACRO_UTF8_LITERAL(__STRING_LITERAL_VALUE) __STRING_LITERAL_VALUE
#  define ATFW_UTIL_MACRO_UTF8_TO_ZSTRING(__STRING_LITERAL_VALUE) __STRING_LITERAL_VALUE
#endif

ATFRAMEWORK_UTILS_NAMESPACE_BEGIN
namespace string {
struct ATFRAMEWORK_UTILS_API_HEAD_ONLY utf8_char_t {
  explicit utf8_char_t(const char *str) noexcept : data{} {
    if (nullptr == str) {
      return;
    }
    size_t len = length(str);
    for (size_t i = 0; i < len; ++i) {
      data[i] = str[i];
      if ('\0' == str[i]) {
        break;
      }
    }
  }

  utf8_char_t(const char *str, size_t max_len) noexcept : data{} {
    if (nullptr == str || 0 == max_len) {
      return;
    }
    size_t len = length(str);
    if (len > max_len) {
      len = max_len;
    }
    for (size_t i = 0; i < len; ++i) {
      data[i] = str[i];
    }
  }

  explicit utf8_char_t(const std::string &str) noexcept : data{} {
    if (str.empty()) {
      return;
    }

    size_t len = length(str.data());
    if (len > str.size()) {
      len = str.size();
    }
    for (size_t i = 0; i < len; ++i) {
      data[i] = str[i];
    }
  }

  utf8_char_t(char c) noexcept : data{} {  // NOLINT(runtime/explicit)
    c &= 0x7f;                             // protect invalid char
    data[0] = c;
  }

  char data[8];

  static inline size_t length(const char *s) noexcept {
    if (nullptr == s) {
      return 0;
    }

    size_t ret = 1;
    unsigned char c = 0;
    if (nullptr != s) {
      c = static_cast<unsigned char>(*s);
    }

    if (!(c & 0x80)) {
      return ret;
    }

    for (; ret < 6; ++ret, c = static_cast<unsigned char>(c << 1)) {
      if (!(c & 0x40)) {
        break;
      }
    }

    return ret;
  }

  static inline size_t utf8_string_length(nostd::string_view str) noexcept {
    size_t visit_sz = 0;
    size_t ret = 0;
    while (visit_sz < str.size()) {
      size_t char_length = length(str.data() + visit_sz);
      if (char_length <= 0) {
        break;
      }
      visit_sz += char_length;
      ++ret;
    }
    return ret;
  }

  inline char operator[](size_t idx) const noexcept { return idx < sizeof(data) ? data[idx] : 0; }
  inline char operator[](int idx) const noexcept {
    return (idx >= 0 && static_cast<size_t>(idx) < sizeof(data)) ? data[idx] : 0;
  }
  inline char operator[](int64_t idx) const noexcept {
    return (idx >= 0 && static_cast<size_t>(idx) < sizeof(data)) ? data[idx] : 0;
  }

  inline size_t length() const noexcept { return length(&data[0]); }

  friend bool operator==(const utf8_char_t &l, const utf8_char_t &r) noexcept {
    size_t len = l.length();

    if (l.length() != r.length()) {
      return false;
    }

    for (size_t i = 0; i < len; ++i) {
      if (l.data[i] != r.data[i]) {
        return false;
      }
    }

    return true;
  }

#ifdef __cpp_impl_three_way_comparison
  friend std::strong_ordering operator<=>(const utf8_char_t &l, const utf8_char_t &r) noexcept {
    size_t len = l.length();

    if (l.length() != r.length()) {
      if (l.length() < r.length()) {
        return std::strong_ordering::less;
      } else {
        return std::strong_ordering::greater;
      }
    }

    for (size_t i = 0; i < len; ++i) {
      if (l.data[i] != r.data[i]) {
        if (l.data[i] < r.data[i]) {
          return std::strong_ordering::less;
        } else {
          return std::strong_ordering::greater;
        }
      }
    }

    return std::strong_ordering::equal;
  }
#else
  friend bool operator!=(const utf8_char_t &l, const utf8_char_t &r) noexcept { return !(l == r); }

  friend bool operator<(const utf8_char_t &l, const utf8_char_t &r) noexcept {
    size_t len = l.length();

    if (l.length() != r.length()) {
      return l.length() < r.length();
    }

    for (size_t i = 0; i < len; ++i) {
      if (l.data[i] != r.data[i]) {
        return l.data[i] < r.data[i];
      }
    }

    return false;
  }

  friend bool operator<=(const utf8_char_t &l, const utf8_char_t &r) noexcept {
    size_t len = l.length();

    if (l.length() != r.length()) {
      return l.length() < r.length();
    }

    for (size_t i = 0; i < len; ++i) {
      if (l.data[i] != r.data[i]) {
        return l.data[i] <= r.data[i];
      }
    }

    return true;
  }

  friend bool operator>(const utf8_char_t &l, const utf8_char_t &r) noexcept { return !(l <= r); }

  friend bool operator>=(const utf8_char_t &l, const utf8_char_t &r) noexcept { return !(l < r); }
#endif

  template <typename CH, typename CHT>
  ATFRAMEWORK_UTILS_API_HEAD_ONLY friend std::basic_ostream<CH, CHT> &operator<<(std::basic_ostream<CH, CHT> &os,
                                                                                 const utf8_char_t &self) {
    static_assert(1 == sizeof(CH), "utf8_char_t stream serialization requires a byte stream");
    os.write(reinterpret_cast<const CH *>(&self.data[0]), static_cast<std::streamsize>(self.length()));
    return os;
  }

  template <typename CH, typename CHT>
  ATFRAMEWORK_UTILS_API_HEAD_ONLY friend std::basic_istream<CH, CHT> &operator>>(std::basic_istream<CH, CHT> &is,
                                                                                 utf8_char_t &self) {
    static_assert(1 == sizeof(CH), "utf8_char_t stream deserialization requires a byte stream");
    memset(self.data, 0, sizeof(self.data));
    if (!is.read(reinterpret_cast<CH *>(&self.data[0]), 1)) {
      return is;
    }
    size_t len = self.length();
    if (len > 1) {
      is.read(reinterpret_cast<CH *>(&self.data[1]), static_cast<std::streamsize>(len - 1));
    }
    return is;
  }
};
}  // namespace string
ATFRAMEWORK_UTILS_NAMESPACE_END

namespace std {
template <>
struct hash<ATFRAMEWORK_UTILS_NAMESPACE_ID::string::utf8_char_t> {
  std::size_t operator()(const ATFRAMEWORK_UTILS_NAMESPACE_ID::string::utf8_char_t &c) const noexcept {
    std::hash<char> hasher = std::hash<char>{};
    std::size_t result = hasher(c[0]);
    std::size_t length = c.length();
    for (std::size_t i = 1; i < length; ++i) {
      result = (result << 1) ^ hasher(c[i]);
    }
    return result;
  }
};
}  // namespace std
