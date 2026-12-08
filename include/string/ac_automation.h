// Copyright 2026 atframework
//
// @file ac_automation.h
// @brief AC 自动机算法实现
// Licensed under the MIT licenses.
//
// @version 1.0
// @author owent
// @date 2016.04.22
//
// @history

#pragma once

#include <config/atframe_utils_build_feature.h>

#include <assert.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <istream>
#include <map>
#include <memory>
#include <mutex>
#include <ostream>
#include <set>
#include <streambuf>
#include <string>
#include <utility>
#include <vector>

#include "gsl/select-gsl.h"
#include "string/utf8_char_t.h"

ATFRAMEWORK_UTILS_NAMESPACE_BEGIN
namespace string {
namespace detail {
template <typename Char, typename Traits>
class actrie_load_streambuf : public std::basic_streambuf<Char, Traits> {
 public:
  using int_type = typename Traits::int_type;

  actrie_load_streambuf(std::basic_streambuf<Char, Traits> &source, size_t limit)
      : source_(&source), remaining_(limit) {}

 protected:
  int_type underflow() override { return 0 == remaining_ ? Traits::eof() : source_->sgetc(); }

  int_type uflow() override {
    if (0 == remaining_) {
      return Traits::eof();
    }
    int_type character = source_->sbumpc();
    if (!Traits::eq_int_type(character, Traits::eof())) {
      --remaining_;
    }
    return character;
  }

  std::streamsize xsgetn(Char *target, std::streamsize count) override {
    if (count <= 0 || 0 == remaining_) {
      return 0;
    }
    auto allowed = (std::min)(static_cast<uintmax_t>(count), static_cast<uintmax_t>(remaining_));
    auto consumed = source_->sgetn(target, static_cast<std::streamsize>(allowed));
    remaining_ -= static_cast<size_t>(consumed);
    return consumed;
  }

 private:
  std::basic_streambuf<Char, Traits> *source_;
  size_t remaining_;
};

static constexpr uint32_t kMaxVarintValue = (1U << 30U) - 1U;
static constexpr uint32_t kDefaultMaxSkipChars = 1U << 16U;

template <typename TC, typename TCTT>
ATFRAMEWORK_UTILS_API_HEAD_ONLY bool try_write_varint(std::basic_ostream<TC, TCTT> &os, size_t value) {
  static_assert(1 == sizeof(TC), "AC serialization requires a byte stream");
  if (value > static_cast<size_t>(kMaxVarintValue)) {
    os.setstate(std::ios_base::failbit);
    return false;
  }
  uint32_t encoded = static_cast<uint32_t>(value);
  uint32_t extra_bytes = 0;
  for (uint32_t head = encoded; head >= (1U << 6U); head >>= 8U) {
    ++extra_bytes;
  }
  os.put(static_cast<TC>((encoded >> (extra_bytes * 8U)) | (extra_bytes << 6U)));
  for (; extra_bytes > 0; --extra_bytes) {
    os.put(static_cast<TC>((encoded >> ((extra_bytes - 1U) * 8U)) & 0xFFU));
  }
  return static_cast<bool>(os);
}

template <typename TC, typename TCTT>
ATFRAMEWORK_UTILS_API_HEAD_ONLY void write_varint(std::basic_ostream<TC, TCTT> &os, uint32_t value) {
  try_write_varint(os, static_cast<size_t>(value));
}

template <typename TC, typename TCTT>
ATFRAMEWORK_UTILS_API_HEAD_ONLY bool try_read_varint(std::basic_istream<TC, TCTT> &is, uint32_t &out) {
  static_assert(1 == sizeof(TC), "AC serialization requires a byte stream");
  auto next = is.get();
  if (TCTT::eq_int_type(next, TCTT::eof())) {
    out = 0;
    return false;
  }
  auto first = static_cast<uint32_t>(static_cast<unsigned char>(TCTT::to_char_type(next)));
  uint32_t value = first & 0x3FU;
  for (uint32_t extra_bytes = first >> 6U; extra_bytes > 0; --extra_bytes) {
    next = is.get();
    if (TCTT::eq_int_type(next, TCTT::eof())) {
      out = 0;
      return false;
    }
    value = (value << 8U) | static_cast<uint32_t>(static_cast<unsigned char>(TCTT::to_char_type(next)));
  }
  out = value;
  return true;
}

template <typename TC, typename TCTT>
ATFRAMEWORK_UTILS_API_HEAD_ONLY uint32_t read_varint(std::basic_istream<TC, TCTT> &is) {
  static_assert(1 == sizeof(TC), "AC serialization requires a byte stream");
  uint32_t ret = 0;
  try_read_varint(is, ret);
  return ret;
}

template <typename CH, size_t CHSZ>
class ATFRAMEWORK_UTILS_API_HEAD_ONLY actrie_skip_charset;

template <typename CH>
class ATFRAMEWORK_UTILS_API_HEAD_ONLY actrie_skip_charset<CH, 1> {
 public:
  using self_t = actrie_skip_charset<CH, 1>;
  actrie_skip_charset() = default;

  void set(CH c) {
    size_t code = static_cast<unsigned char>(c);
    size_t index = code / kBitsPerByte;
    size_t offset = code % kBitsPerByte;
    skip_code_.at(index) |= static_cast<uint8_t>(1U << offset);
  }

  void unset(CH c) {
    size_t code = static_cast<unsigned char>(c);
    size_t index = code / kBitsPerByte;
    size_t offset = code % kBitsPerByte;
    skip_code_.at(index) &= static_cast<uint8_t>(~(1U << offset));
  }

  bool test(CH c) const {
    // Signed char values must be normalized before indexing the byte bitset.
    size_t code = static_cast<unsigned char>(c);
    size_t index = code / kBitsPerByte;
    size_t offset = code % kBitsPerByte;
    return 0 != (static_cast<unsigned int>(skip_code_.at(index)) & (1U << offset));
  }

  inline bool operator[](CH c) const { return test(c); }

  template <typename OCH, typename OTCTT>
  ATFRAMEWORK_UTILS_API_HEAD_ONLY friend std::basic_ostream<OCH, OTCTT> &operator<<(std::basic_ostream<OCH, OTCTT> &os,
                                                                                    const self_t &self) {
    static_assert(1 == sizeof(OCH), "AC serialization requires a byte stream");
    os.write(reinterpret_cast<const OCH *>(self.skip_code_.data()),
             static_cast<std::streamsize>(self.skip_code_.size()));
    return os;
  }

  template <typename OCH, typename OTCTT>
  ATFRAMEWORK_UTILS_API_HEAD_ONLY friend std::basic_istream<OCH, OTCTT> &operator>>(std::basic_istream<OCH, OTCTT> &is,
                                                                                    self_t &self) {
    static_assert(1 == sizeof(OCH), "AC serialization requires a byte stream");
    is.read(reinterpret_cast<OCH *>(self.skip_code_.data()), static_cast<std::streamsize>(self.skip_code_.size()));
    return is;
  }

  template <typename OCH, typename OTCTT>
  ATFRAMEWORK_UTILS_API_HEAD_ONLY bool load(std::basic_istream<OCH, OTCTT> &is, uint32_t) {
    static_assert(1 == sizeof(OCH), "AC serialization requires a byte stream");
    return static_cast<bool>(is >> *this);
  }

 private:
  static constexpr size_t kBitsPerByte = 8;
  static constexpr size_t kSkipCodeSize = (size_t{1} << (sizeof(CH) * kBitsPerByte)) / kBitsPerByte;
  std::array<uint8_t, kSkipCodeSize> skip_code_{};
};

template <typename CH, size_t CHSZ>
class ATFRAMEWORK_UTILS_API_HEAD_ONLY actrie_skip_charset {
 public:
  using self_t = actrie_skip_charset<CH, CHSZ>;
  actrie_skip_charset() {}

  void set(CH c) { skip_code_.insert(c); }

  void unset(CH c) { skip_code_.erase(c); }

  bool test(CH c) const { return skip_code_.end() != skip_code_.find(c); }

  inline bool operator[](CH c) const { return test(c); }

  template <typename OCH, typename OTCTT>
  ATFRAMEWORK_UTILS_API_HEAD_ONLY bool load(std::basic_istream<OCH, OTCTT> &is, uint32_t max_entries) {
    static_assert(1 == sizeof(OCH), "AC serialization requires a byte stream");
    uint32_t sz = 0;
    skip_code_.clear();
    if (!try_read_varint(is, sz) || sz > max_entries) {
      is.setstate(std::ios_base::failbit);
      return false;
    }
    for (uint32_t i = 0; i < sz; ++i) {
      CH c(static_cast<char>(0));
      if (!(is >> c)) {
        skip_code_.clear();
        return false;
      }
      skip_code_.insert(c);
    }
    return true;
  }

  template <typename OCH, typename OTCTT>
  ATFRAMEWORK_UTILS_API_HEAD_ONLY friend std::basic_ostream<OCH, OTCTT> &operator<<(std::basic_ostream<OCH, OTCTT> &os,
                                                                                    const self_t &self) {
    static_assert(1 == sizeof(OCH), "AC serialization requires a byte stream");
    if (!try_write_varint(os, self.skip_code_.size())) {
      return os;
    }
    for (typename std::set<CH>::const_iterator iter = self.skip_code_.begin(); iter != self.skip_code_.end(); ++iter) {
      if (!(os << *iter)) {
        return os;
      }
    }
    return os;
  }

  template <typename OCH, typename OTCTT>
  ATFRAMEWORK_UTILS_API_HEAD_ONLY friend std::basic_istream<OCH, OTCTT> &operator>>(std::basic_istream<OCH, OTCTT> &is,
                                                                                    self_t &self) {
    self.load(is, kDefaultMaxSkipChars);
    return is;
  }

 private:
  std::set<CH> skip_code_;
};

template <typename OCH, typename OTCTT, typename CH, size_t CHSZ>
ATFRAMEWORK_UTILS_API_HEAD_ONLY bool load_skip_charset(std::basic_istream<OCH, OTCTT> &is,
                                                       actrie_skip_charset<CH, CHSZ> &self, uint32_t max_entries) {
  return self.load(is, max_entries);
}

template <typename OCH, typename OTCTT, typename TSkipSet>
ATFRAMEWORK_UTILS_API_HEAD_ONLY bool load_skip_charset(std::basic_istream<OCH, OTCTT> &is, TSkipSet &self, uint32_t) {
  static_assert(1 == sizeof(OCH), "AC serialization requires a byte stream");
  return static_cast<bool>(is >> self);
}

template <typename CH>
size_t ATFRAMEWORK_UTILS_API_HEAD_ONLY actrie_get_length(const CH &c) {
  return sizeof(c);
}

inline size_t actrie_get_length(const utf8_char_t &c) { return c.length(); }

template <typename CH>
struct ATFRAMEWORK_UTILS_API_HEAD_ONLY actrie_char_loader {
  static CH load(const char *input, size_t remaining, bool nocase) noexcept {
    if (nullptr == input || 0 == remaining) {
      return CH(static_cast<char>(0));
    }
    char byte = nocase ? ATFRAMEWORK_UTILS_NAMESPACE_ID::string::tolower(*input) : *input;
    return static_cast<CH>(byte);
  }
};

template <>
struct ATFRAMEWORK_UTILS_API_HEAD_ONLY actrie_char_loader<utf8_char_t> {
  static utf8_char_t load(const char *input, size_t remaining, bool nocase) noexcept {
    if (nullptr == input || 0 == remaining) {
      return utf8_char_t(static_cast<char>(0));
    }
    unsigned char lead = static_cast<unsigned char>(*input);
    if (0 == (lead & 0x80U)) {
      char byte = nocase ? ATFRAMEWORK_UTILS_NAMESPACE_ID::string::tolower(*input) : *input;
      return utf8_char_t(byte);
    }
    return utf8_char_t(input, remaining);
  }
};

template <typename CH = char>
class ATFRAMEWORK_UTILS_API_HEAD_ONLY actrie {
 public:
  using char_t = CH;
  using string_t = std::string;
  using self_t = actrie<char_t>;
  using ptr_type = std::shared_ptr<self_t>;
  using storage_t = std::vector<ptr_type>;
  using keyword_ptr = std::shared_ptr<const string_t>;

  struct match_result_t {
    const self_t *keyword = nullptr;
    bool has_skip = false;
  };

 private:
  /**
   * id
   */
  uint32_t idx_;

  /**
   * 失败转向节点
   */
  uint32_t failed_;

  /**
   * 关联的匹配字符串<br />
   * size不为0表示该节点有关联的字符串并且是最后一个节点
   */
  keyword_ptr matched_string_;

  /**
   * 下一个查找项
   */
  std::map<char_t, uint32_t> next_;

  static inline bool equal_char(char l, char r) { return l == r; }

  template <typename OTC, typename OTCTT>
  static ATFRAMEWORK_UTILS_API_HEAD_ONLY inline void output_char(char l, std::basic_ostream<OTC, OTCTT> &os) {
    if (l > 0x21 && l <= 0x7f) {
      os << l;
    } else {
      char hex_val[3] = {0};
      ATFRAMEWORK_UTILS_NAMESPACE_ID::string::hex(hex_val, l);
      os << "0x" << hex_val;
    }
  }

  static ATFRAMEWORK_UTILS_API_HEAD_ONLY inline bool equal_char(unsigned char l, char r) {
    return l == static_cast<unsigned char>(r);
  }

  template <typename OTC, typename OTCTT>
  static ATFRAMEWORK_UTILS_API_HEAD_ONLY inline void output_char(unsigned char l, std::basic_ostream<OTC, OTCTT> &os) {
    if (l > 0x21 && l <= 0x7f) {
      os << l;
    } else {
      char hex_val[3] = {0};
      ATFRAMEWORK_UTILS_NAMESPACE_ID::string::hex(hex_val, l);
      os << "0x" << hex_val;
    }
  }

  static inline bool equal_char(utf8_char_t l, char r) { return l == r; }

  template <typename OTC, typename OTCTT>
  static ATFRAMEWORK_UTILS_API_HEAD_ONLY inline void output_char(utf8_char_t l, std::basic_ostream<OTC, OTCTT> &os) {
    os << l;
  }

  template <typename TC>
  static ATFRAMEWORK_UTILS_API_HEAD_ONLY inline bool equal_char(TC, char) {
    return false;
  }

  template <typename TC, typename OTC, typename OTCTT>
  static ATFRAMEWORK_UTILS_API_HEAD_ONLY inline void output_char(TC l, std::basic_ostream<OTC, OTCTT> &os) {
    os << l;
  }

 private:
  explicit actrie(storage_t &, uint32_t failed_idx = 0) : idx_(0), failed_(failed_idx) {}

  struct protect_constructor_helper {};

 public:
  actrie(protect_constructor_helper, storage_t &, uint32_t failed_idx = 0) : idx_(0), failed_(failed_idx) {}

  inline uint32_t get_idx() const { return idx_; }

  /**
   * 创建actrie树节点
   * @param storage 失败节点ID
   * @param failed_idx 失败节点ID
   */
  static ptr_type create(storage_t &storage, uint32_t failed_idx = 0) {
    if (storage.size() > static_cast<size_t>(kMaxVarintValue)) {
      return ptr_type();
    }
#include "config/compiler/internal/stl_compact_prefix.h.inc"  // NOLINT: build/include
    ptr_type ret = std::make_shared<self_t>(protect_constructor_helper(), storage, failed_idx);
#include "config/compiler/internal/stl_compact_suffix.h.inc"  // NOLINT: build/include
    if (!ret) {
      return ret;
    }

    ret->idx_ = static_cast<uint32_t>(storage.size());
    storage.push_back(ret);
    return ret;
  }

  template <typename TC, typename TCTT>
  ATFRAMEWORK_UTILS_API_HEAD_ONLY void dump(std::basic_ostream<TC, TCTT> &os) const {
    static_assert(1 == sizeof(TC), "AC serialization requires a byte stream");
    if (!try_write_varint(os, idx_) || !try_write_varint(os, failed_) ||
        !try_write_varint(os, matched_string_ ? matched_string_->size() : size_t{0})) {
      return;
    }
    if (matched_string_) {
      if (!os.write(matched_string_->data(), static_cast<std::streamsize>(matched_string_->size()))) {
        return;
      }
    }

    if (!try_write_varint(os, next_.size())) {
      return;
    }
    using iter_type = typename std::map<char_t, uint32_t>::const_iterator;
    for (iter_type iter = next_.begin(); iter != next_.end(); ++iter) {
      if (!(os << iter->first) || !try_write_varint(os, iter->second)) {
        return;
      }
    }
  }

  template <typename TC, typename TCTT>
  ATFRAMEWORK_UTILS_API_HEAD_ONLY bool load(std::basic_istream<TC, TCTT> &is, uint32_t &remaining_edges) {
    static_assert(1 == sizeof(TC), "AC serialization requires a byte stream");
    if (!try_read_varint(is, idx_) || !try_read_varint(is, failed_)) {
      return false;
    }

    uint32_t mstr_sz = 0;
    if (!try_read_varint(is, mstr_sz)) {
      return false;
    }

    matched_string_.reset();
    if (mstr_sz > 0) {
      // readsome 只读取 get area，对文件流可能少读；分块按 read 语义读取并防止畸形长度触发超大预分配
      static constexpr size_t kReadChunkSize = 4096;
      size_t remaining = static_cast<size_t>(mstr_sz);
      string_t keyword;
      while (remaining > 0) {
        size_t chunk = remaining < kReadChunkSize ? remaining : kReadChunkSize;
        size_t old_size = keyword.size();
        keyword.resize(old_size + chunk);
        is.read(&keyword.at(old_size), static_cast<std::streamsize>(chunk));
        if (!is || static_cast<size_t>(is.gcount()) != chunk) {
          return false;
        }
        remaining -= chunk;
      }
      matched_string_ = std::make_shared<const string_t>(std::move(keyword));
    }

    next_.clear();
    uint32_t next_sz = 0;
    if (!try_read_varint(is, next_sz) || next_sz > remaining_edges) {
      return false;
    }
    remaining_edges -= next_sz;
    for (uint32_t i = 0; i < next_sz; ++i) {
      char_t key(static_cast<char>(0));
      uint32_t next_idx = 0;
      // 边的 key 也是原始字节，1 字节类型必须原样读取，避免空白字符被跳过
      if (1 == sizeof(char_t)) {
        typename std::basic_istream<TC, TCTT>::int_type ic = is.get();
        if (std::char_traits<TC>::eq_int_type(ic, std::char_traits<TC>::eof())) {
          return false;
        }
        key = static_cast<char_t>(std::char_traits<TC>::to_char_type(ic));
      } else {
        if (!(is >> key)) {
          return false;
        }
      }
      if (!try_read_varint(is, next_idx)) {
        return false;
      }
      if (!next_.insert(std::make_pair(key, next_idx)).second) {
        return false;
      }
    }

    return true;
  }

  bool validate_loaded_node(uint32_t expected_idx, uint32_t node_count) const {
    if (idx_ != expected_idx || failed_ >= node_count) {
      return false;
    }
    if (0 == expected_idx) {
      // 根节点失败指针必须指向自身(0)且不得为叶子节点，否则 match() 不会消耗输入导致死循环
      if (0 != failed_ || matched_string_) {
        return false;
      }
    } else if (failed_ == expected_idx) {
      return false;
    }
    using iter_type = typename std::map<char_t, uint32_t>::const_iterator;
    for (iter_type iter = next_.begin(); iter != next_.end(); ++iter) {
      if (0 == iter->second || iter->second >= node_count || iter->second == expected_idx) {
        return false;
      }
    }
    return true;
  }

  static bool validate_loaded_graph(const storage_t &storage, bool nocase) {
    if (storage.empty() || storage.size() >= (size_t{1} << 30U)) {
      return false;
    }

    const size_t node_count = storage.size();
    if (!storage.front() || 0 != storage.front()->failed_ || storage.front()->matched_string_) {
      return false;
    }

    // 校验 trie 转移边构成以 0 为根的生成树（迭代 BFS），防止环路或孤立节点导致后续 init_failed() 死循环
    std::vector<uint8_t> trie_visited(node_count, 0);
    std::vector<uint32_t> bfs_queue;
    bfs_queue.reserve(node_count);
    trie_visited.front() = 1;
    bfs_queue.push_back(0);
    using iter_type = typename std::map<char_t, uint32_t>::const_iterator;
    for (size_t head = 0; head < bfs_queue.size(); ++head) {
      const ptr_type &cur_node = storage.at(bfs_queue.at(head));
      if (!cur_node) {
        return false;
      }
      for (iter_type iter = cur_node->next_.begin(); iter != cur_node->next_.end(); ++iter) {
        uint32_t child = iter->second;
        if (0 == child || static_cast<size_t>(child) >= node_count || 0 != trie_visited.at(child)) {
          return false;
        }
        trie_visited.at(child) = 1;
        bfs_queue.push_back(child);
      }
    }
    if (bfs_queue.size() != node_count) {
      return false;
    }

    // Serialized keywords must describe the trie path that reaches the corresponding leaf.
    for (const auto &node : storage) {
      if (!node->matched_string_) {
        continue;
      }
      const self_t *terminal = storage.front().get();
      const string_t &keyword = *node->matched_string_;
      for (size_t offset = 0; offset < keyword.size();) {
        char_t character = actrie_char_loader<char_t>::load(keyword.data() + offset, keyword.size() - offset, nocase);
        auto edge = terminal->next_.find(character);
        if (edge == terminal->next_.end()) {
          return false;
        }
        terminal = storage.at(edge->second).get();
        offset += (std::min)(actrie_get_length(character), keyword.size() - offset);
      }
      if (terminal != node.get()) {
        return false;
      }
    }

    // 校验失败指针图无环且全部可达根节点 0（三色迭代标记），防止 actrie::match() 沿失败链无限递归栈溢出
    // 0: 未访问, 1: 当前路径访问中, 2: 已确认可无环到达根节点 0
    std::vector<uint8_t> fail_state(node_count, 0);
    fail_state.front() = 2;
    for (uint32_t start = 1; static_cast<size_t>(start) < node_count; ++start) {
      if (0 != fail_state.at(start)) {
        continue;
      }
      uint32_t cur = start;
      while (0 == fail_state.at(cur)) {
        fail_state.at(cur) = 1;
        uint32_t next_failed = storage.at(cur)->failed_;
        if (static_cast<size_t>(next_failed) >= node_count) {
          return false;
        }
        cur = next_failed;
      }
      if (1 == fail_state.at(cur)) {
        return false;
      }
      uint32_t mark = start;
      while (1 == fail_state.at(mark)) {
        fail_state.at(mark) = 2;
        mark = storage.at(mark)->failed_;
      }
    }

    return true;
  }

  template <typename TC, typename TCTT>
  static ATFRAMEWORK_UTILS_API_HEAD_ONLY inline std::basic_ostream<TC, TCTT> &dump_dot_node_name(
      std::basic_ostream<TC, TCTT> &os, uint32_t idx) {
    return os << "char_" << idx;
  }

  template <typename TC, typename TCTT>
  ATFRAMEWORK_UTILS_API_HEAD_ONLY void dump_dot_node(std::basic_ostream<TC, TCTT> &os) const {
    dump_dot_node_name(os, get_idx());
    if (matched_string_) {
      os << " [label=\"";
      for (char byte : *matched_string_) {
        if (equal_char(byte, '"')) {
          os << "\\\"";
        } else {
          os << byte;
        }
      }
      os << "\"];" << std::endl;
    } else {
      os << " [label=\"" << get_idx() << "\"];" << std::endl;
    }
  }

  template <typename TC, typename TCTT>
  ATFRAMEWORK_UTILS_API_HEAD_ONLY void dump_dot_relationship(std::basic_ostream<TC, TCTT> &os) const {
    // fail node
    if (0 != failed_) {
      dump_dot_node_name(os, get_idx());
      os << " -> ";
      dump_dot_node_name(os, failed_);
      os << " [color=red];" << std::endl;
    }

    using iter_type = typename std::map<char_t, uint32_t>::const_iterator;
    for (iter_type iter = next_.begin(); iter != next_.end(); ++iter) {
      if (iter->second > 0) {
        dump_dot_node_name(os, get_idx());
        os << " -> ";
        dump_dot_node_name(os, iter->second);
        os << " [style=bold,label=\"";
        if (equal_char(iter->first, '"')) {
          os << "\\\"";
        } else {
          output_char(iter->first, os);
        }

        os << "\"];" << std::endl;
      }
    }
  }

  /**
   * 设置失败节点ID
   * @param pFailed 失败节点ID
   */
  void set_failed(uint32_t idx) { failed_ = idx; }

  /**
   * 初始化根节点中，子节点的失败节点ID<br />
   * 当前节点会被视为根节点
   */
  void init_failed(storage_t &storage) {
    std::vector<uint32_t> queue;
    queue.reserve(storage.size());
    queue.push_back(0);
    failed_ = 0;
    for (size_t head = 0; head < queue.size(); ++head) {
      auto &parent = *storage.at(queue.at(head));
      for (const auto &edge : parent.next_) {
        if (0 == edge.second || edge.second >= storage.size()) {
          continue;
        }
        auto &child = *storage.at(edge.second);
        child.failed_ = 0;
        if (0 != parent.get_idx()) {
          uint32_t candidate = parent.failed_;
          for (;;) {
            const auto &fallback = *storage.at(candidate);
            auto transition = fallback.next_.find(edge.first);
            if (transition != fallback.next_.end()) {
              child.failed_ = transition->second;
              break;
            }
            if (0 == candidate) {
              break;
            }
            candidate = fallback.failed_;
          }
        }
        queue.push_back(edge.second);
      }
    }
  }

  /**
   * 清空后续分支
   */
  void reset() { next_.clear(); }

  /**
   * 当前节点是否是一个关键字的最后一个节点(叶子节点)
   * @return 如果是返回true
   */
  bool is_leaf() const { return nullptr != matched_string_; }

  const keyword_ptr &get_leaf() const { return matched_string_; }

  /**
   * 构建关键字的字典树节点
   * @param storage      actrie节点存储区
   * @param str          当前字符指针
   * @param left_sz      关键字剩余字符数
   * @param origin_val   关键字原始内容
   */
  void insert(storage_t &storage, const char *input, size_t remaining, const string_t &original) {
    auto keyword = std::make_shared<const string_t>(original);
    self_t *node = this;
    while (remaining > 0) {
      char_t character = actrie_char_loader<char_t>::load(input, remaining, false);
      size_t consumed = (std::min)(actrie_get_length(character), remaining);
      assert(consumed > 0);
      auto edge = node->next_.find(character);
      if (edge == node->next_.end()) {
        auto child = create(storage);
        if (!child) {
          return;
        }
        bool linked = false;
        auto discard_unlinked = gsl::finally([&] {
          if (!linked) {
            storage.pop_back();
          }
        });
        edge = node->next_.emplace(character, child->get_idx()).first;
        linked = true;
      }
      node = storage.at(edge->second).get();
      input += consumed;
      remaining -= consumed;
    }
    node->matched_string_ = std::move(keyword);
  }

  /**
   * 匹配目标字符
   * @param out 输出匹配数据
   * @param chp 目标字符指针
   * @param left_sz 剩余字符数
   * @param skip 可跳过字符集
   * @return 匹配完成后剩余字节数
   */
  template <typename TSkipSet>
  ATFRAMEWORK_UTILS_API_HEAD_ONLY size_t match(const storage_t &storage, match_result_t &out, const char *input,
                                               size_t remaining, const TSkipSet *skip) const {
    auto is_skipped = [skip](const char_t &character) {
      // 跳过字符集按字符查询成员关系，operator[] 不接受位置索引。
      // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access)
      return nullptr != skip && (*skip)[character];
    };
    const self_t *node = this;
    while (!node->is_leaf() && remaining > 0) {
      char_t character = actrie_char_loader<char_t>::load(input, remaining, false);
      size_t consumed = (std::min)(actrie_get_length(character), remaining);
      assert(consumed > 0);
      auto edge = node->next_.find(character);
      if (edge != node->next_.end() && 0 != edge->second && edge->second < storage.size()) {
        node = storage.at(edge->second).get();
      } else if (is_skipped(character)) {
        out.has_skip = true;
      } else {
        if (0 == node->get_idx()) {
          return remaining - consumed;
        }
        if (node->failed_ >= storage.size()) {
          return remaining;
        }
        node = storage.at(node->failed_).get();
        if (0 == node->get_idx()) {
          return remaining;
        }
        continue;
      }
      input += consumed;
      remaining -= consumed;
    }
    out.keyword = node->is_leaf() ? node : nullptr;
    return remaining;
  }

  // 从匹配终点回溯未跳过的关键字字节，范围限定在本轮扫描已消费的文本内。
  size_t find_start(const string_t &content, size_t begin, size_t end, bool nocase) const {
    if (!matched_string_) {
      return end;
    }
    auto keyword = matched_string_->rbegin();
    for (size_t position = end; position > begin;) {
      --position;
      char expected = nocase ? ATFRAMEWORK_UTILS_NAMESPACE_ID::string::tolower(*keyword) : *keyword;
      if (content.at(position) == expected) {
        ++keyword;
        if (keyword == matched_string_->rend()) {
          return position;
        }
      }
    }
    return end;
  }
};
}  // namespace detail

template <typename CH = char, typename TSKIP = detail::actrie_skip_charset<CH, sizeof(CH)> >
class ATFRAMEWORK_UTILS_API_HEAD_ONLY ac_automation {
 public:
  using char_t = CH;
  using trie_type = typename detail::actrie<char_t>;
  using string_t = typename trie_type::string_t;
  using storage_t = typename trie_type::storage_t;
  using skip_set_t = TSKIP;

  struct match_t {
    size_t start = 0;
    size_t length = 0;
    const string_t *keyword = nullptr;
    // 匹配结果共享关键字所有权，自动机重置或销毁后 keyword 仍然有效。
    std::shared_ptr<const string_t> keyword_owner = {};
  };
  using value_type = std::vector<match_t>;

  struct load_options {
    size_t max_file_bytes = 64U << 20U;
    uint32_t max_nodes = 1U << 20U;
    // Bound dynamic skip-charset entries for multi-byte char_t (ignored by fixed 32-byte 1-byte bitset).
    uint32_t max_skip_chars = detail::kDefaultMaxSkipChars;
  };

 private:
  /**
   * 根节点(空节点)
   */
  storage_t storage_;

  /**
   * 忽略的特殊字符
   */
  skip_set_t skip_charset_;

  std::atomic<bool> is_inited_;
  bool is_no_case_;
  mutable std::mutex init_mutex_;

  /**
   * 初始化字典树的失败指针
   */
  void init() {
    if (is_inited_.load(std::memory_order_acquire)) {
      return;
    }

    std::lock_guard<std::mutex> lock(init_mutex_);
    if (is_inited_.load(std::memory_order_relaxed)) {
      return;
    }

    storage_.front()->init_failed(storage_);

    is_inited_.store(true, std::memory_order_release);
  }

 public:
  ac_automation() : is_inited_(false), is_no_case_(false) { trie_type::create(storage_); }
  ac_automation(const ac_automation &other)
      : skip_charset_(other.skip_charset_), is_inited_(false), is_no_case_(other.is_no_case_) {
    std::lock_guard<std::mutex> lock(other.init_mutex_);
    is_inited_.store(other.is_inited_.load(std::memory_order_acquire), std::memory_order_relaxed);
    storage_.reserve(other.storage_.size());
    for (const auto &node : other.storage_) {
      storage_.push_back(std::make_shared<trie_type>(*node));
    }
  }

  ac_automation &operator=(const ac_automation &other) {
    if (this != &other) {
      ac_automation copy(other);
      std::lock_guard<std::mutex> lock(init_mutex_);
      skip_charset_ = std::move(copy.skip_charset_);
      storage_.swap(copy.storage_);
      is_inited_.store(copy.is_inited_.load(std::memory_order_relaxed), std::memory_order_release);
      is_no_case_ = copy.is_no_case_;
    }
    return *this;
  }

  ~ac_automation() = default;

  /**
   * @brief 获取是否已经初始化过（已建立索引）
   * @return 是否已初始化过
   */
  inline bool is_inited() const { return is_inited_.load(std::memory_order_acquire); }

  /**
   * 增加关键字
   * @param keyword 关键字字符串
   */
  void insert_keyword(const string_t &keyword) {
    if (keyword.empty()) {
      return;
    }

    is_inited_.store(false, std::memory_order_release);

    if (is_no_case_) {
      string_t res = keyword;
      std::transform(res.begin(), res.end(), res.begin(), ATFRAMEWORK_UTILS_NAMESPACE_ID::string::tolower<char>);
      storage_.front()->insert(storage_, res.data(), res.size(), keyword);
    } else {
      storage_.front()->insert(storage_, keyword.data(), keyword.size(), keyword);
    }
  }

  /**
   * 匹配目标串，返回匹配结果
   * @param content 目标字符串
   * @return 返回的结果列表,返回结果的first为开始位置，second为匹配的关键字
   */
  value_type match(const string_t &content) {
    value_type ret;
    if (content.empty()) {
      return ret;
    }
    const string_t *conv_content = &content;
    string_t nocase;
    if (is_no_case_) {
      nocase = content;
      std::transform(nocase.begin(), nocase.end(), nocase.begin(),
                     ATFRAMEWORK_UTILS_NAMESPACE_ID::string::tolower<char>);
      conv_content = &nocase;
    }

    init();
    size_t content_size = conv_content->size();
    for (size_t offset = 0; offset < content_size;) {
      typename trie_type::match_result_t match_result{};
      size_t remaining = content_size - offset;
      size_t unread =
          storage_.front()->match(storage_, match_result, conv_content->data() + offset, remaining, &skip_charset_);
      if (unread >= remaining) {
        break;
      }
      size_t end = content_size - unread;
      if (nullptr != match_result.keyword) {
        const auto &keyword = match_result.keyword->get_leaf();
        if (keyword && keyword->size() <= end - offset) {
          size_t start = match_result.has_skip
                             ? match_result.keyword->find_start(*conv_content, offset, end, is_no_case_)
                             : end - keyword->size();
          if (start < end) {
            ret.push_back({start, end - start, keyword.get(), keyword});
          }
        }
      }
      offset = end;
    }

    return ret;
  }

  /**
   * 清空关键字列表
   */
  void reset() {
    storage_t empty_storage;
    trie_type::create(empty_storage);
    storage_.swap(empty_storage);
    is_inited_.store(false, std::memory_order_release);
  }

  /**
   * 设置忽略字符
   */
  void set_skip(char_t c) { skip_charset_.set(c); }

  /**
   * 取消设置忽略字符
   */
  void unset_skip(char_t c) { skip_charset_.unset(c); }

  /**
   * 设置是否忽视大小写
   * @note 必须在insert_keyword前调用
   */
  void set_nocase(bool v) { is_no_case_ = v; }

  /**
   * 获取是否忽视大小写
   */
  bool is_nocase() const { return is_no_case_; }

  /**
   * 导出AC自动机的关系图（dot格式）
   * @param os 输出流
   * @param options digraph选项(最后跟一个NULL表示结束)
   * @param node_options 节点绘制选项(最后跟一个NULL表示结束)
   * @param edge_options 边绘制选项(最后跟一个NULL表示结束)
   */
  template <typename TC, typename TCTT>
  ATFRAMEWORK_UTILS_API_HEAD_ONLY void dump_dot(std::basic_ostream<TC, TCTT> &os, const char *options[] = nullptr,
                                                const char *node_options[] = nullptr,
                                                const char *edge_options[] = nullptr) {
    init();

    os << "digraph \"ac_automation";
    if (is_nocase()) {
      os << "(no case)";
    }

    os << "\" {" << std::endl;

    while (options && *options) {
      os << *options << std::endl;
      ++options;
    }

    if (node_options && *node_options) {
      os << "node [" << *node_options;
      ++node_options;
      while (node_options && *node_options) {
        os << ", " << *node_options;
        ++node_options;
      }
      os << "];" << std::endl;
    }

    if (edge_options && *edge_options) {
      os << "edge [" << *edge_options;
      ++edge_options;
      while (edge_options && *edge_options) {
        os << ", " << *edge_options;
        ++edge_options;
      }
      os << "];" << std::endl;
    }

    os << std::endl;
    for (const auto &node : storage_) {
      node->dump_dot_node(os);
    }
    os << std::endl;
    for (const auto &node : storage_) {
      node->dump_dot_relationship(os);
    }
    os << "}" << std::endl;
  }

  /**
   * 导出AC自动机数据
   * @param os 输出流
   * @param options digraph选项(最后跟一个NULL表示结束)
   * @param node_options 节点绘制选项(最后跟一个NULL表示结束)
   * @param edge_options 边绘制选项(最后跟一个NULL表示结束)
   */
  template <typename TC, typename TCTT>
  ATFRAMEWORK_UTILS_API_HEAD_ONLY void dump(std::basic_ostream<TC, TCTT> &os) {
    static_assert(1 == sizeof(TC), "AC serialization requires a byte stream");
    init();

    if (storage_.size() > static_cast<size_t>(detail::kMaxVarintValue)) {
      os.setstate(std::ios_base::failbit);
      return;
    }

    os << "ACAUTOMATION " << sizeof(char_t) << "\r\n";
    if (is_nocase()) {
      os << "nocase 1\r\n";
    }
    os << "node " << storage_.size() << "\r\n";
    os << "\r\n";

    // skip datas
    os << skip_charset_;
    if (!os) {
      return;
    }

    for (const auto &node : storage_) {
      node->dump(os);
      if (!os) {
        return;
      }
    }
  }

  /**
   * 读取 ac_automation::dump() 导出的数据并重建自动机
   * @param is 输入流
   * @return 成功返回true，流或数据格式非法时返回false（失败时保持原有状态不变）
   * @param options 单份字典的输入字节数和节点数上限
   * @note 保留旧版 dump 格式。验证序列化的失败指针结构后，按字典树重新计算失败指针。
   */
  template <typename TC, typename TCTT>
  ATFRAMEWORK_UTILS_API_HEAD_ONLY bool load(std::basic_istream<TC, TCTT> &input,
                                            const load_options &options = load_options{}) {
    static_assert(1 == sizeof(TC), "AC serialization requires a byte stream");
    if (!input || nullptr == input.rdbuf()) {
      return false;
    }
    detail::actrie_load_streambuf<TC, TCTT> buffer(*input.rdbuf(), options.max_file_bytes);
    std::basic_istream<TC, TCTT> stream(&buffer);
    stream.imbue(input.getloc());
    stream.flags(input.flags());
    bool loaded = load_impl(stream, options);
    input.setstate(stream.rdstate());
    return loaded;
  }

 private:
  template <typename TC, typename TCTT>
  bool load_impl(std::basic_istream<TC, TCTT> &is, const load_options &options) {
    auto read_header_line = [&is](string_t &text) {
      constexpr size_t kMaxHeaderLine = 64;
      text.clear();
      for (size_t index = 0; index < kMaxHeaderLine; ++index) {
        auto next = is.get();
        if (TCTT::eq_int_type(next, TCTT::eof())) {
          return false;
        }
        auto character = TCTT::to_char_type(next);
        if ('\n' == character) {
          while (!text.empty() && '\r' == text.back()) {
            text.pop_back();
          }
          return true;
        }
        text.push_back(character);
      }
      return false;
    };
    auto parse_uint32_decimal = [](const string_t &text, size_t offset, uint32_t &out) -> bool {
      if (offset >= text.size()) {
        return false;
      }
      uint32_t value = 0;
      for (size_t i = offset; i < text.size(); ++i) {
        char character = text.at(i);
        if (character < '0' || character > '9') {
          return false;
        }
        uint32_t digit = static_cast<uint32_t>(character - '0');
        if (value > (UINT32_MAX - digit) / 10U) {
          return false;
        }
        value = (value * 10) + digit;
      }
      out = value;
      return true;
    };

    string_t line;
    // magic: "ACAUTOMATION <sizeof(char_t)>"，行尾可能是 "\r\n"
    if (!read_header_line(line)) {
      return false;
    }
    const char kMagic[] = "ACAUTOMATION ";
    const size_t kMagicSize = sizeof(kMagic) - 1;
    if (0 != line.compare(0, kMagicSize, kMagic)) {
      return false;
    }
    uint32_t char_size = 0;
    if (!parse_uint32_decimal(line, kMagicSize, char_size) || static_cast<size_t>(char_size) != sizeof(char_t)) {
      return false;
    }

    // 可选行 "nocase 1"，随后必为 "node <N>"
    bool new_no_case = false;
    uint32_t node_count = 0;
    bool got_node_count = false;
    while (!got_node_count && read_header_line(line)) {
      if (line.size() > 7 && 0 == line.compare(0, 7, "nocase ")) {
        new_no_case = '0' != line.at(7);
        continue;
      }

      const char kNodePrefix[] = "node ";
      const size_t kNodePrefixSize = sizeof(kNodePrefix) - 1;
      if (0 != line.compare(0, kNodePrefixSize, kNodePrefix)) {
        return false;
      }
      if (!parse_uint32_decimal(line, kNodePrefixSize, node_count)) {
        return false;
      }
      got_node_count = true;
    }
    // 合法自动机至少包含根节点 0，且 write_varint 最大仅支持 < 2^30 的索引
    if (!got_node_count || 0 == node_count || node_count > options.max_nodes || node_count > detail::kMaxVarintValue) {
      return false;
    }

    // dump() 在 "node <N>" 后写了一个空行（"\r\n"）再输出二进制数据
    if (!read_header_line(line) || !line.empty()) {
      return false;
    }

    // skip 字符集位图（1 字节类型为 32 字节原始数据，多字节类型受 max_skip_chars 上限保护）
    skip_set_t new_skip_charset;
    if (!detail::load_skip_charset(is, new_skip_charset, options.max_skip_chars)) {
      return false;
    }

    // 先反序列化到临时容器并逐节点校验，全部成功后原子替换，避免残留旧状态或半成品破坏实例
    storage_t new_storage;
    uint32_t remaining_edges = node_count - 1;
    for (uint32_t i = 0; i < node_count; ++i) {
      if (!is) {
        return false;
      }
      typename trie_type::ptr_type node = trie_type::create(new_storage);
      if (!node || !node->load(is, remaining_edges) || !node->validate_loaded_node(i, node_count)) {
        return false;
      }
    }
    if (0 != remaining_edges || !trie_type::validate_loaded_graph(new_storage, new_no_case)) {
      return false;
    }

    new_storage.front()->init_failed(new_storage);
    skip_charset_ = std::move(new_skip_charset);
    storage_.swap(new_storage);
    is_no_case_ = new_no_case;
    is_inited_.store(true, std::memory_order_release);
    return true;
  }
};
}  // namespace string
ATFRAMEWORK_UTILS_NAMESPACE_END
