// Copyright 2026 atframework

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

#include "frame/test_macros.h"

#include "algorithm/crc.h"

namespace {

template <bool Reflected, class UInt>
static UInt crc_bitwise_reference(const unsigned char *data, size_t size, UInt crc, UInt polynomial) {
  constexpr size_t top_byte_shift = 8 * (sizeof(UInt) - 1);
  constexpr UInt feedback_bit = Reflected ? UInt{1} : static_cast<UInt>(UInt{1} << (top_byte_shift + 7));
  for (size_t i = 0; i < size; ++i) {
    const UInt byte = data[i];
    crc ^= Reflected ? byte : static_cast<UInt>(byte << top_byte_shift);
    for (int bit = 0; bit < 8; ++bit) {
      const bool feedback = (crc & feedback_bit) != 0;
      crc = static_cast<UInt>(Reflected ? crc >> 1 : crc << 1);
      if (feedback) {
        crc ^= polynomial;
      }
    }
  }
  return crc;
}

template <bool Reflected, class UInt>
static void expect_crc_matches_software(UInt (*compute)(const unsigned char *, size_t, UInt), const unsigned char *data,
                                        size_t size, UInt seed, UInt polynomial) {
  const UInt expected = crc_bitwise_reference<Reflected>(data, size, seed, polynomial);
  const UInt dispatched = compute(data, size, seed);

  // One-byte updates stay below the hardware thresholds on both x86-64 and ARM64.
  UInt software = seed;
  for (size_t i = 0; i < size; ++i) {
    software = compute(data + i, 1, software);
  }

  CASE_EXPECT_EQ(expected, software);
  CASE_EXPECT_EQ(expected, dispatched);
}

}  // namespace

CASE_TEST(crc, crc16) {
  unsigned char data[24] = "123456789";

  CASE_EXPECT_EQ(0x29B1, atfw::util::crc16(data, 9, 0xFFFF));
  CASE_EXPECT_EQ(0xE5CC, atfw::util::crc16(data, 9, 0x1D0F));
  CASE_EXPECT_EQ(0x31C3, atfw::util::crc16(data, 9, 0x0000));
}

CASE_TEST(crc, crc32) {
  unsigned char data[24] = "123456789123456789";

  CASE_EXPECT_EQ(0x4B837AE4, atfw::util::crc32(data, 18, 0xFFFFFFFF) ^ 0xFFFFFFFF);
}

CASE_TEST(crc, crc64) {
  unsigned char data[24] = "123456789123456789";

  CASE_EXPECT_EQ(0x1D240DCFEDFF621BULL, atfw::util::crc64(data, 18, 0xFFFFFFFFFFFFFFFFULL) ^ 0xFFFFFFFFFFFFFFFFULL);
}

CASE_TEST(crc, seeded_unaligned_input) {
  alignas(16) unsigned char storage[514] = {};
  unsigned char *data = storage + 1;
  for (size_t i = 0; i < sizeof(storage) - 1; ++i) {
    data[i] = static_cast<unsigned char>(i * 37 + (i >> 3));
  }

  constexpr uint16_t seed16 = 0xBEEF;
  constexpr uint32_t seed32 = 0x12345678;
  constexpr uint64_t seed64 = 0xABCDEF0123456789ULL;
  constexpr struct {
    size_t size;
    uint16_t crc16;
    uint32_t crc32;
    uint64_t crc64;
  } vectors[] = {
      {0, 0xBEEF, 0x12345678, 0xABCDEF0123456789ULL},   {7, 0x08EB, 0x23F03DC2, 0xFD31C705C795768DULL},
      {8, 0x5A6B, 0xEC40021B, 0x0BF14AB939B206CBULL},   {9, 0x25F4, 0xC83B1182, 0x457CA7391E0B9B2CULL},
      {63, 0x27ED, 0x3FED1D36, 0x4E934DED506B9DA1ULL},  {64, 0xBDA5, 0x1AE53960, 0x1A8A913C114539A3ULL},
      {65, 0x1ABA, 0x35AF4DC3, 0x949D409EC3021B1FULL},  {79, 0x86F4, 0x8825495B, 0x37DAF5EF6217C6ACULL},
      {80, 0x3B5D, 0xAB591810, 0x9CC180EED9ED62E8ULL},  {81, 0xF8CB, 0x0DC63326, 0xAD4FFBE16D1E627CULL},
      {513, 0x9C66, 0xD42E419C, 0xB19CE91F4AD9830BULL},
  };
  for (const auto &vector : vectors) {
    CASE_EXPECT_EQ(vector.crc16, atfw::util::crc16(data, vector.size, seed16));
    CASE_EXPECT_EQ(vector.crc32, atfw::util::crc32(data, vector.size, seed32));
    CASE_EXPECT_EQ(vector.crc64, atfw::util::crc64(data, vector.size, seed64));
  }

  constexpr size_t split = 127;
  constexpr size_t remaining = sizeof(storage) - 1 - split;
  CASE_EXPECT_EQ(0x9C66, atfw::util::crc16(data + split, remaining, atfw::util::crc16(data, split, seed16)));
  CASE_EXPECT_EQ(0xD42E419C, atfw::util::crc32(data + split, remaining, atfw::util::crc32(data, split, seed32)));
  CASE_EXPECT_EQ(0xB19CE91F4AD9830BULL,
                 atfw::util::crc64(data + split, remaining, atfw::util::crc64(data, split, seed64)));
  CASE_EXPECT_EQ(seed16, atfw::util::crc16(nullptr, remaining, seed16));
  CASE_EXPECT_EQ(seed32, atfw::util::crc32(nullptr, remaining, seed32));
  CASE_EXPECT_EQ(seed64, atfw::util::crc64(nullptr, remaining, seed64));
}

CASE_TEST(crc, hardware_matches_software) {
  constexpr size_t alignment = 16;
  alignas(alignment) unsigned char storage[4096] = {};
  for (size_t i = 0; i < sizeof(storage); ++i) {
    storage[i] = static_cast<unsigned char>((i * 73) ^ (i >> 3));
  }

  constexpr uint64_t seeds[] = {0, 0xABCDEF0123456789ULL, 0xFFFFFFFFFFFFFFFFULL};
  const auto check = [&](const unsigned char *data, size_t size) {
    for (uint64_t seed : seeds) {
      expect_crc_matches_software<false>(atfw::util::crc16, data, size, static_cast<uint16_t>(seed), uint16_t{0x1021});
      expect_crc_matches_software<true>(atfw::util::crc32, data, size, static_cast<uint32_t>(seed),
                                        uint32_t{0xEDB88320});
      expect_crc_matches_software<true>(atfw::util::crc64, data, size, seed, uint64_t{0x95AC9329AC4BC9B5ULL});
    }
  };

  for (size_t offset = 0; offset < alignment; ++offset) {
    // Cover both dispatch thresholds and every partial-block length.
    for (size_t size = 0; size <= 128; ++size) {
      check(storage + offset, size);
    }
    check(storage + offset, sizeof(storage) - offset);
  }
}
