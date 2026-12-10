// Copyright 2026 atframework
//
// @file crc.h
// @brief crc16/crc32/crc64 算法，支持硬件加速和查表回退
// Licensed under the MIT licenses.
//
// @version 1.0
// @author OWenT
// @date 2017.11.30
//
// @history

#ifndef UTIL_ALGORITHM_CRC_H
#define UTIL_ALGORITHM_CRC_H

#pragma once

#include <stddef.h>

#if defined(__FreeBSD__) && __FreeBSD__ < 5
/* FreeBSD 4 doesn't have stdint.h file */
#  include <inttypes.h>
#else
#  include <stdint.h>
#endif

#include <config/atframe_utils_build_feature.h>

ATFRAMEWORK_UTILS_NAMESPACE_BEGIN
/**
 * @brief          Calculate crc32
 *
 * @param init_val initialize value
 * @param s        buffer address
 * @param l        buffer length
 *
 * @return         crc32 result
 */
ATFRAMEWORK_UTILS_API uint16_t crc16(const unsigned char *s, size_t l, uint16_t init_val = 0);

/**
 * @brief          Calculate crc32
 *
 * @param init_val initialize value
 * @param s        buffer address
 * @param l        buffer length
 *
 * @return         crc32 result
 */
ATFRAMEWORK_UTILS_API uint32_t crc32(const unsigned char *s, size_t l, uint32_t init_val = 0);

/**
 * @brief          Calculate crc32
 *
 * @param init_val initialize value
 * @param s        buffer address
 * @param l        buffer length
 *
 * @return         crc32 result
 */
ATFRAMEWORK_UTILS_API uint64_t crc64(const unsigned char *s, size_t l, uint64_t init_val = 0);
ATFRAMEWORK_UTILS_NAMESPACE_END

#endif
