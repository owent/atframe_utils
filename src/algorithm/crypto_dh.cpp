// Copyright 2026 atframework
//
// Create by owent
// Conditional crypto backend headers and project namespace/API macros make include-cleaner and concise-preprocessor
// checks noisy in this compatibility-heavy file.
// NOLINTBEGIN(misc-include-cleaner,readability-use-concise-preprocessor-directives)

#include "algorithm/crypto_dh.h"

#ifdef CRYPTO_DH_ENABLED
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
#    include <openssl/bio.h>
#    include <openssl/bn.h>
#    include <openssl/crypto.h>
#    include <openssl/dh.h>
#    include <openssl/ecdh.h>
#    include <openssl/err.h>
#    include <openssl/pem.h>

#    if (defined(OPENSSL_API_LEVEL) && OPENSSL_API_LEVEL >= 30000) ||            \
        (!defined(LIBRESSL_VERSION_NUMBER) && defined(OPENSSL_VERSION_NUMBER) && \
         OPENSSL_VERSION_NUMBER >= 0x30000000L)
#      define CRYPTO_USE_OPENSSL_WITH_OSSL_APIS 1
#    endif

// EVP_PKEY_encapsulate/decapsulate, EVP_PKEY_fromdata, and EVP_PKEY_get1_encoded_public_key were introduced in
// OpenSSL 3.0.0, enabling provider-backed ML-KEM (e.g. oqsprovider) on 3.0-3.4 as well as built-in ML-KEM in 3.5+.
// <openssl/ml_kem.h> (3.5+) is included opportunistically for upstream size constants only.
#    if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) && defined(CRYPTO_USE_OPENSSL_WITH_OSSL_APIS)
#      define CRYPTO_DH_HAS_OPENSSL_EVP_KEM 1
#      if defined(__has_include)
#        if __has_include(<openssl/ml_kem.h>)
#          include <openssl/ml_kem.h>
#        endif
#      endif
#    endif

#    if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL)
#      if defined(__has_include)
#        if __has_include(<openssl/mlkem.h>)
#          include <openssl/mlkem.h>
#        endif
#      endif
#    endif

#    if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
#      if defined(MLKEM768_PUBLIC_KEY_BYTES) && defined(MLKEM768_CIPHERTEXT_BYTES)
#        define CRYPTO_DH_HAS_BORINGSSL_MLKEM768 1
#      endif
#      if defined(MLKEM1024_PUBLIC_KEY_BYTES) && defined(MLKEM1024_CIPHERTEXT_BYTES)
#        define CRYPTO_DH_HAS_BORINGSSL_MLKEM1024 1
#      endif
#      if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM768) || defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM1024)
#        define CRYPTO_DH_HAS_BORINGSSL_MLKEM 1
#        include <openssl/bytestring.h>
#        include <openssl/curve25519.h>
#      endif
#    elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) && defined(MLKEM768_RANK) && defined(MLKEM1024_RANK)
#      define CRYPTO_DH_HAS_LIBRESSL_MLKEM 1
#    endif

#    if defined(CRYPTO_DH_HAS_OPENSSL_EVP_KEM) || defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM) || \
        defined(CRYPTO_DH_HAS_LIBRESSL_MLKEM)
#      define CRYPTO_DH_HAS_KEM_BACKEND 1
#    endif

#    if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL) ||                              \
        (defined(LIBRESSL_VERSION_NUMBER) && LIBRESSL_VERSION_NUMBER >= 0x3070000fL) || \
        (!defined(LIBRESSL_VERSION_NUMBER) && defined(OPENSSL_VERSION_NUMBER) &&        \
         OPENSSL_VERSION_NUMBER >= 0x10101000L)
#      define CRYPTO_DH_HAS_EVP_PKEY_RAW_PUBLIC_KEY 1
#    endif
#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
#    include "mbedtls/platform.h"
// "mbedtls/platform.h" must be the first
#    include "mbedtls/ctr_drbg.h"
#    include "mbedtls/dhm.h"
#    include "mbedtls/ecdh.h"
#    include "mbedtls/ecp.h"
#    include "mbedtls/entropy.h"
#    include "mbedtls/platform_util.h"
#  endif
#endif

#include <common/file_system.h>
#include <common/string_oprs.h>

#include <common/compiler_message.h>
#include <config/compiler_features.h>
#include <std/explicit_declare.h>

#include <design_pattern/nomovable.h>
#include <design_pattern/noncopyable.h>
#include <gsl/select-gsl.h>

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#ifdef CRYPTO_DH_ENABLED

// define max key cache length, the same as MBEDTLS_SSL_MAX_CONTENT_LEN
#  define CRYPTO_DH_MAX_KEY_LEN 1024

#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)

#    include <openssl/ec.h>
#    include <openssl/evp.h>
#    include <openssl/rand.h>

#    ifdef CRYPTO_USE_OPENSSL_WITH_OSSL_APIS
#      include <openssl/core_names.h>
#      include <openssl/decoder.h>
#      include <openssl/encoder.h>
#      include <openssl/param_build.h>
#    endif

// copy from ssl_locl.h
#    ifndef s2n
#      define s2n(s, c)                                                                                             \
        (((c)[0] = static_cast<unsigned char>(((s) >> 8) & 0xff), (c)[1] = static_cast<unsigned char>((s) & 0xff)), \
         (c) += 2)
#    endif

// copy from ssl_locl.h
#    ifndef NAMED_CURVE_TYPE
#      define NAMED_CURVE_TYPE 3
#    endif

namespace {
// copy from t1_lib.c of openssl 1.1.0
struct tls_curve_info {
  constexpr tls_curve_info(int curve_nid, int security_bits, unsigned int curve_flags) noexcept
      : nid(curve_nid), secbits(security_bits), flags(curve_flags) {}

  int nid;            /* Curve NID */
  int secbits;        /* Bits of security (from SP800-57) */
  unsigned int flags; /* Flags: currently just field type */
                      // uint16_t     group_id; // TODO Update with openssl 3.x.x declare
};

#    ifndef TLS_CURVE_CHAR2
#      define TLS_CURVE_CHAR2 0x1
#    endif

#    ifndef TLS_CURVE_PRIME
#      define TLS_CURVE_PRIME 0x0
#    endif

#    ifndef TLS_CURVE_CUSTOM
#      define TLS_CURVE_CUSTOM 0x2
#    endif

/**
 * Table of curve information.
 * Do not delete entries or reorder this array! It is used as a lookup
 * table: the index of each entry is one less than the TLS curve id.
 * @see t1_lib.c in openssl source tree for more details
 */
static constexpr const tls_curve_info nid_list[] = {
    {
#    ifdef NID_sect163k1
        NID_sect163k1
#    else
        0
#    endif
        ,
        80,
        TLS_CURVE_CHAR2,
    }, /* sect163k1 (1) */
    {
#    ifdef NID_sect163r1
        NID_sect163r1
#    else
        0
#    endif
        ,
        80,
        TLS_CURVE_CHAR2,
    }, /* sect163r1 (2) */
    {
#    ifdef NID_sect163r2
        NID_sect163r2
#    else
        0
#    endif
        ,
        80,
        TLS_CURVE_CHAR2,
    }, /* sect163r2 (3) */
    {
#    ifdef NID_sect193r1
        NID_sect193r1
#    else
        0
#    endif
        ,
        80,
        TLS_CURVE_CHAR2,
    }, /* sect193r1 (4) */
    {
#    ifdef NID_sect193r2
        NID_sect193r2
#    else
        0
#    endif
        ,
        80,
        TLS_CURVE_CHAR2,
    }, /* sect193r2 (5) */
    {
#    ifdef NID_sect233k1
        NID_sect233k1
#    else
        0
#    endif
        ,
        112,
        TLS_CURVE_CHAR2,
    }, /* sect233k1 (6) */
    {
#    ifdef NID_sect233r1
        NID_sect233r1
#    else
        0
#    endif
        ,
        112,
        TLS_CURVE_CHAR2,
    }, /* sect233r1 (7) */
    {
#    ifdef NID_sect239k1
        NID_sect239k1
#    else
        0
#    endif
        ,
        112,
        TLS_CURVE_CHAR2,
    }, /* sect239k1 (8) */
    {
#    ifdef NID_sect283k1
        NID_sect283k1
#    else
        0
#    endif
        ,
        128,
        TLS_CURVE_CHAR2,
    }, /* sect283k1 (9) */
    {
#    ifdef NID_sect283r1
        NID_sect283r1
#    else
        0
#    endif
        ,
        128,
        TLS_CURVE_CHAR2,
    }, /* sect283r1 (10) */
    {
#    ifdef NID_sect409k1
        NID_sect409k1
#    else
        0
#    endif
        ,
        192,
        TLS_CURVE_CHAR2,
    }, /* sect409k1 (11) */
    {
#    ifdef NID_sect409r1
        NID_sect409r1
#    else
        0
#    endif
        ,
        192,
        TLS_CURVE_CHAR2,
    }, /* sect409r1 (12) */
    {
#    ifdef NID_sect571k1
        NID_sect571k1
#    else
        0
#    endif
        ,
        256,
        TLS_CURVE_CHAR2,
    }, /* sect571k1 (13) */
    {
#    ifdef NID_sect571r1
        NID_sect571r1
#    else
        0
#    endif
        ,
        256,
        TLS_CURVE_CHAR2,
    }, /* sect571r1 (14) */
    {
#    ifdef NID_secp160k1
        NID_secp160k1
#    else
        0
#    endif
        ,
        80,
        TLS_CURVE_PRIME,
    }, /* secp160k1 (15) */
    {
#    ifdef NID_secp160r1
        NID_secp160r1
#    else
        0
#    endif
        ,
        80,
        TLS_CURVE_PRIME,
    }, /* secp160r1 (16) */
    {
#    ifdef NID_secp160r2
        NID_secp160r2
#    else
        0
#    endif
        ,
        80,
        TLS_CURVE_PRIME,
    }, /* secp160r2 (17) */
    {
#    ifdef NID_secp192k1
        NID_secp192k1
#    else
        0
#    endif
        ,
        80,
        TLS_CURVE_PRIME,
    }, /* secp192k1 (18) */
    {
#    ifdef NID_X9_62_prime192v1
        NID_X9_62_prime192v1
#    else
        0
#    endif
        ,
        80,
        TLS_CURVE_PRIME,
    }, /* secp192r1 (19) */
    {
#    ifdef NID_secp224k1
        NID_secp224k1
#    else
        0
#    endif
        ,
        112,
        TLS_CURVE_PRIME,
    }, /* secp224k1 (20) */
    {
#    ifdef NID_secp224r1
        NID_secp224r1
#    else
        0
#    endif
        ,
        112,
        TLS_CURVE_PRIME,
    }, /* secp224r1 (21) */
    {
#    ifdef NID_secp256k1
        NID_secp256k1
#    else
        0
#    endif
        ,
        128,
        TLS_CURVE_PRIME,
    }, /* secp256k1 (22) */
    {
#    ifdef NID_X9_62_prime256v1
        NID_X9_62_prime256v1
#    else
        0
#    endif
        ,
        128,
        TLS_CURVE_PRIME,
    }, /* secp256r1 (23) */
    {
#    ifdef NID_secp384r1
        NID_secp384r1
#    else
        0
#    endif
        ,
        192,
        TLS_CURVE_PRIME,
    }, /* secp384r1 (24) */
    {
#    ifdef NID_secp521r1
        NID_secp521r1
#    else
        0
#    endif
        ,
        256,
        TLS_CURVE_PRIME,
    }, /* secp521r1 (25) */
    {
#    ifdef NID_brainpoolP256r1
        NID_brainpoolP256r1
#    else
        0
#    endif
        ,
        128,
        TLS_CURVE_PRIME,
    }, /* brainpoolP256r1 (26) */
    {
#    ifdef NID_brainpoolP384r1
        NID_brainpoolP384r1
#    else
        0
#    endif
        ,
        192,
        TLS_CURVE_PRIME,
    }, /* brainpoolP384r1 (27) */
    {
#    ifdef NID_brainpoolP512r1
        NID_brainpoolP512r1
#    else
        0
#    endif
        ,
        256,
        TLS_CURVE_PRIME,
    }, /* brainpool512r1 (28) */
    {
#    ifdef NID_X25519
        NID_X25519
#    else
        0
#    endif
        ,
        128,
        TLS_CURVE_CUSTOM,
    }, /* X25519 (29) */
    {
#    ifdef NID_X448
        NID_X448
#    else
        0
#    endif
        ,
        224,
        TLS_CURVE_CUSTOM,
    }, /* X448 (30) */
};

#    define OSSL_NELEM(x) (sizeof(x) / sizeof((x)[0]))

static int tls1_ec_group_id2nid(int group_id, unsigned int *pflags) {
  const tls_curve_info *cinfo = nullptr;
  /* ECC curves from RFC 4492 and RFC 7027 */
  if ((group_id < 1) || (static_cast<size_t>(group_id) > OSSL_NELEM(nid_list))) {
    return 0;
  }
  cinfo = nid_list + group_id - 1;
  if (pflags != nullptr) {
    *pflags = cinfo->flags;
  }
  return cinfo->nid;
}

static int tls1_nid2group_id(int nid) {
  for (size_t i = 0; i < OSSL_NELEM(nid_list); ++i) {
    if (nid_list[i].nid == nid) {
      return static_cast<int>(i + 1);
    }
  }
  return 0;
}

// adaptor for openssl 1.0.x -> openssl 1.1.x
#    if OPENSSL_VERSION_NUMBER < 0x10100000L

/**
 * @see crypto/dh/dh_lib.c in openssl 1.1.x
 */
static inline void DH_get0_pqg(const DH *dh, const BIGNUM **p, const BIGNUM **q, const BIGNUM **g) {
  if (p != nullptr) *p = dh->p;
  if (q != nullptr) *q = dh->q;
  if (g != nullptr) *g = dh->g;
}

/**
 * @see crypto/dh/dh_lib.c in openssl 1.1.x
 */
static inline int DH_set0_pqg(DH *dh, BIGNUM *p, BIGNUM *q, BIGNUM *g) {
  /* If the fields p and g in d are nullptr, the corresponding input
   * parameters MUST be non-nullptr.  q may remain nullptr.
   */
  if ((dh->p == nullptr && p == nullptr) || (dh->g == nullptr && g == nullptr)) return 0;

  if (p != nullptr) {
    BN_free(dh->p);
    dh->p = p;
  }
  if (q != nullptr) {
    BN_free(dh->q);
    dh->q = q;
  }
  if (g != nullptr) {
    BN_free(dh->g);
    dh->g = g;
  }

  if (q != nullptr) {
    dh->length = BN_num_bits(q);
  }

  return 1;
}

/**
 * @see crypto/dh/dh_lib.c in openssl 1.1.x or upper
 */
static inline void DH_get0_key(const DH *dh, const BIGNUM **pub_key, const BIGNUM **priv_key) {
  if (pub_key != nullptr) *pub_key = dh->pub_key;
  if (priv_key != nullptr) *priv_key = dh->priv_key;
}

static DH *EVP_PKEY_get0_DH(EVP_PKEY *pkey) {
  DH *ret = EVP_PKEY_get1_DH(pkey);
  if (nullptr != ret) {
    DH_free(ret);
  }
  return ret;
}

/**
 * @see crypto/dh/dh_lib.c in openssl 1.1.x or upper
 */
ATFW_EXPLICIT_UNUSED_ATTR static inline int DH_set0_key(DH *dh, BIGNUM *pub_key, BIGNUM *priv_key) {
  /* If the field pub_key in dh is nullptr, the corresponding input
   * parameters MUST be non-nullptr.  The priv_key field may
   * be left nullptr.
   */
  if (dh->pub_key == nullptr && pub_key == nullptr) return 0;

  if (pub_key != nullptr) {
    BN_free(dh->pub_key);
    dh->pub_key = pub_key;
  }
  if (priv_key != nullptr) {
    BN_free(dh->priv_key);
    dh->priv_key = priv_key;
  }

  return 1;
}

#    endif

#    if defined(LIBRESSL_VERSION_NUMBER) || OPENSSL_VERSION_NUMBER < 0x10100000L

#      ifndef ASN1_PKEY_CTRL_SET1_TLS_ENCPT
#        define ASN1_PKEY_CTRL_SET1_TLS_ENCPT 0x9
#      endif

#      ifndef ASN1_PKEY_CTRL_GET1_TLS_ENCPT
#        define ASN1_PKEY_CTRL_GET1_TLS_ENCPT 0xa
#      endif

static int EC_KEY_oct2key(EC_KEY *key, const unsigned char *buf, size_t len, BN_CTX *ctx) {
  if (key == nullptr) return 0;
  const EC_GROUP *group = EC_KEY_get0_group(key);
  if (group == nullptr) return 0;
  EC_POINT *point = EC_POINT_new(group);
  if (nullptr == point) {
    return 0;
  }
  if (EC_POINT_oct2point(group, point, buf, len, ctx) <= 0) {
    EC_POINT_free(point);
    return 0;
  }

  EC_KEY_set_public_key(key, point);
  EC_POINT_free(point);
  return 1;
}

static size_t EC_POINT_point2buf(const EC_GROUP *group, const EC_POINT *point, point_conversion_form_t form,
                                 unsigned char **pbuf, BN_CTX *ctx) {
  size_t len;
  unsigned char *buf;

  len = EC_POINT_point2oct(group, point, form, nullptr, 0, nullptr);
  if (len == 0) return 0;
  if ((buf = (unsigned char *)OPENSSL_malloc(len)) == nullptr) {
#      ifdef ECerr
    ECerr(281 /*EC_F_EC_POINT_POINT2BUF*/, ERR_R_MALLOC_FAILURE);
#      elif defined(ERR_LIB_EC)
    ERR_put_error(ERR_LIB_EC, 281 /*EC_F_EC_POINT_POINT2BUF*/, ERR_R_MALLOC_FAILURE, __FILE__, __LINE__);
#      endif
    return 0;
  }
  len = EC_POINT_point2oct(group, point, form, buf, len, ctx);
  if (len == 0) {
    OPENSSL_free(buf);
    return 0;
  }
  *pbuf = buf;
  return len;
}

static size_t EC_KEY_key2buf(const EC_KEY *key, point_conversion_form_t form, unsigned char **pbuf, BN_CTX *ctx) {
  if (key == nullptr || EC_KEY_get0_public_key(key) == nullptr || EC_KEY_get0_group(key) == nullptr) return 0;
  return EC_POINT_point2buf(EC_KEY_get0_group(key), EC_KEY_get0_public_key(key), form, pbuf, ctx);
}

// Just like crypto/ec/ec_ameth.c, openssl < 1.1.0 do not support x25519/x448 and ECX_KEY, just skip it
static int evp_pkey_asn1_ctrl(EVP_PKEY *pkey, int op, int arg1, void *arg2) {
  if (EVP_PKEY_get0_asn1(pkey) == nullptr) return -2;
  // openssl < 1.1.0 do not has API of EVP_PKEY_get0_EC_KEY(key)
  // So we can only use EVP_PKEY_get1_EC_KEY and free it later
  EC_KEY *ec_key = EVP_PKEY_get1_EC_KEY(pkey);
  int ret;
  switch (op) {
    case ASN1_PKEY_CTRL_SET1_TLS_ENCPT:
      ret = EC_KEY_oct2key(ec_key, (const unsigned char *)arg2, static_cast<size_t>(arg1), nullptr);
      break;
    case ASN1_PKEY_CTRL_GET1_TLS_ENCPT:
      ret = static_cast<int>(EC_KEY_key2buf(ec_key, POINT_CONVERSION_UNCOMPRESSED, (unsigned char **)arg2, nullptr));
      break;
    default:
      ret = -2;
      break;
  }
  if (nullptr != ec_key) {
    EC_KEY_free(ec_key);
  }
  return ret;
}

static size_t EVP_PKEY_get1_tls_encodedpoint(EVP_PKEY *pkey, unsigned char **ppt) {
  int rv;
  rv = evp_pkey_asn1_ctrl(pkey, ASN1_PKEY_CTRL_GET1_TLS_ENCPT, 0, reinterpret_cast<void *>(ppt));
  if (rv <= 0) return 0;
  return static_cast<size_t>(rv);
}

static int EVP_PKEY_set1_tls_encodedpoint(EVP_PKEY *pkey, const unsigned char *pt, size_t ptlen) {
  if (ptlen > INT_MAX) return 0;
  if (evp_pkey_asn1_ctrl(pkey, ASN1_PKEY_CTRL_SET1_TLS_ENCPT, static_cast<int>(ptlen),
                         reinterpret_cast<void *>(const_cast<unsigned char *>(pt))) <= 0)
    return 0;
  return 1;
}

#    endif

#    if defined(CRYPTO_DH_HAS_EVP_PKEY_RAW_PUBLIC_KEY) && !defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
static size_t crypto_dh_EVP_PKEY_get1_raw_public_key(EVP_PKEY *pkey, unsigned char **ppt) {
  if (nullptr == ppt) {
    return 0;
  }
  *ppt = nullptr;

  size_t key_len = 0;
  if (EVP_PKEY_get_raw_public_key(pkey, nullptr, &key_len) <= 0 || 0 == key_len) {
    return 0;
  }

  unsigned char *key_data = static_cast<unsigned char *>(OPENSSL_malloc(key_len));
  if (nullptr == key_data) {
    return 0;
  }

  size_t output_len = key_len;
  if (EVP_PKEY_get_raw_public_key(pkey, key_data, &output_len) <= 0 || 0 == output_len || output_len > key_len) {
    OPENSSL_free(key_data);
    return 0;
  }

  *ppt = key_data;
  return output_len;
}
#    endif

static size_t crypto_dh_EVP_PKEY_get1_tls_encodedpoint(
#    if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL) || defined(CRYPTO_DH_HAS_EVP_PKEY_RAW_PUBLIC_KEY)
    int group_id,
#    else
    int,
#    endif
    EVP_PKEY *pkey, unsigned char **ppt) {
#    if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  unsigned int gtype = 0;
  if (0 != tls1_ec_group_id2nid(group_id, &gtype) && TLS_CURVE_CUSTOM == gtype) {
    return EVP_PKEY_get1_tls_encodedpoint(pkey, ppt);
  }
  EC_KEY *ec_key = EVP_PKEY_get0_EC_KEY(pkey);
  return EC_KEY_key2buf(ec_key, POINT_CONVERSION_UNCOMPRESSED, ppt, nullptr);
#    else
#      if defined(CRYPTO_DH_HAS_EVP_PKEY_RAW_PUBLIC_KEY)
  unsigned int gtype = 0;
  if (0 != tls1_ec_group_id2nid(group_id, &gtype) && TLS_CURVE_CUSTOM == gtype) {
    return crypto_dh_EVP_PKEY_get1_raw_public_key(pkey, ppt);
  }
#      endif
#      if (defined(OPENSSL_API_COMPAT) && OPENSSL_API_COMPAT >= 0x30000000L) ||    \
          (defined(OPENSSL_API_LEVEL) && OPENSSL_API_LEVEL >= 30000) ||            \
          (!defined(LIBRESSL_VERSION_NUMBER) && defined(OPENSSL_VERSION_NUMBER) && \
           OPENSSL_VERSION_NUMBER >= 0x30000000L)
  return EVP_PKEY_get1_encoded_public_key(pkey, ppt);
#      else
  return EVP_PKEY_get1_tls_encodedpoint(pkey, ppt);
#      endif
#    endif
}

#    if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
static int crypto_dh_EC_KEY_oct2key(EC_KEY *key, const unsigned char *buf, size_t len, BN_CTX *ctx) {
  if (key == nullptr) return 0;
  const EC_GROUP *group = EC_KEY_get0_group(key);
  if (group == nullptr) return 0;
  EC_POINT *point = EC_POINT_new(group);
  if (nullptr == point) {
    return 0;
  }
  if (EC_POINT_oct2point(group, point, buf, len, ctx) <= 0) {
    EC_POINT_free(point);
    return 0;
  }

  EC_KEY_set_public_key(key, point);
  EC_POINT_free(point);
  return 1;
}
#    endif

static size_t crypto_dh_EVP_PKEY_set1_tls_encodedpoint(
#    if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
    int group_id,
#    else
    int,
#    endif
    EVP_PKEY *pkey, const unsigned char *pt, size_t ptlen) {
#    if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  unsigned int gtype = 0;
  if (0 != tls1_ec_group_id2nid(group_id, &gtype) && TLS_CURVE_CUSTOM == gtype) {
    return static_cast<size_t>(EVP_PKEY_set1_tls_encodedpoint(pkey, pt, ptlen));
  }
  EC_KEY *ec_key = EVP_PKEY_get0_EC_KEY(pkey);
  if (crypto_dh_EC_KEY_oct2key(ec_key, pt, ptlen, nullptr) <= 0) {
    return 0;
  }
  return 1;
#    elif (defined(OPENSSL_API_COMPAT) && OPENSSL_API_COMPAT >= 0x30000000L) ||  \
        (defined(OPENSSL_API_LEVEL) && OPENSSL_API_LEVEL >= 30000) ||            \
        (!defined(LIBRESSL_VERSION_NUMBER) && defined(OPENSSL_VERSION_NUMBER) && \
         OPENSSL_VERSION_NUMBER >= 0x30000000L)
  return static_cast<size_t>(EVP_PKEY_set1_encoded_public_key(pkey, pt, ptlen));
#    else
  return static_cast<size_t>(EVP_PKEY_set1_tls_encodedpoint(pkey, pt, ptlen));
#    endif
}

}  // namespace
#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)

#    include "mbedtls/ssl.h"

#  endif

#  ifdef max
#    undef max
#  endif

ATFRAMEWORK_UTILS_NAMESPACE_BEGIN
namespace crypto {

#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
struct dh::dh_context_t {
  EVP_PKEY_CTX *openssl_pkey_ctx_;
  union {
    EVP_PKEY *openssl_dh_pkey_;
    EVP_PKEY *openssl_ecdh_pkey_;
  };
  union {
    EVP_PKEY *openssl_dh_peer_key_;
    EVP_PKEY *openssl_ecdh_peer_key_;
  };
  EVP_PKEY *openssl_kem_pkey_;
  int32_t kem_id_ = 0;
#    if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM768)
  std::unique_ptr<struct MLKEM768_private_key> boringssl_mlkem768_priv_;
#    endif
#    if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM1024)
  std::unique_ptr<struct MLKEM1024_private_key> boringssl_mlkem1024_priv_;
#    endif
#    if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM)
  unsigned char boringssl_x25519_priv_[X25519_PRIVATE_KEY_LEN];
  bool boringssl_has_x25519_priv_;
#    endif
#    if defined(CRYPTO_DH_HAS_LIBRESSL_MLKEM)
  MLKEM_private_key *libressl_kem_priv_;
#    endif
  std::vector<unsigned char> kem_self_public_key_;
  std::vector<unsigned char> kem_peer_public_key_;
  std::vector<unsigned char> kem_peer_ciphertext_;
  std::vector<unsigned char> kem_shared_secret_;

  dh_context_t()
      : openssl_pkey_ctx_(nullptr),
        openssl_dh_pkey_(nullptr),
        openssl_dh_peer_key_(nullptr),
        openssl_kem_pkey_(nullptr)
#    if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM)
        ,
        boringssl_x25519_priv_{},
        boringssl_has_x25519_priv_(false)
#    endif
#    if defined(CRYPTO_DH_HAS_LIBRESSL_MLKEM)
        ,
        libressl_kem_priv_(nullptr)
#    endif
  {
  }

  ~dh_context_t();
};

struct dh::shared_context::dh_param_t {
  BIO *param;
  std::vector<unsigned char> param_buffer;
  int group_id;
  int32_t kem_id;
  EVP_PKEY_CTX *keygen_ctx;

  dh_param_t() : param(nullptr), group_id(0), kem_id(0), keygen_ctx(nullptr) {}
};

struct dh::shared_context::random_engine_t {};

#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
struct dh::dh_context_t {
  union {
    mbedtls_dhm_context mbedtls_dh_ctx_;
    mbedtls_ecdh_context mbedtls_ecdh_ctx_;
  };

  dh_context_t() {}
  ~dh_context_t() {}
};

struct dh::shared_context::dh_param_t {
  std::string param;
  mbedtls_ecp_group_id group_id;
  int32_t kem_id;

  dh_param_t() : group_id(MBEDTLS_ECP_DP_NONE), kem_id(0) {}
};

struct dh::shared_context::random_engine_t {
  mbedtls_ctr_drbg_context ctr_drbg;
  mbedtls_entropy_context entropy;
};
#  endif

namespace details {
namespace {
static inline dh::error_code_t setup_errorno(dh &ci, int err, dh::error_code_t ret) {
  ci.set_last_errno(err);
  return ret;
}

static constexpr const char *supported_dh_curves[][2] = {
    {"", nullptr},
    {"x25519", nullptr},           // see ecp_supported_curves in ecp.c of mbedtls
    {"x448", nullptr},             // mbedtls don't support right now but maybe support it in the future
    {"secp521r1", "p-521"},        // see ecp_supported_curves in ecp.c of mbedtls
    {"secp384r1", "p-384"},        // see ecp_supported_curves in ecp.c of mbedtls
    {"secp256r1", "p-256"},        // see ecp_supported_curves in ecp.c of mbedtls
    {"secp224r1", nullptr},        // see ecp_supported_curves in ecp.c of mbedtls
    {"secp192r1", nullptr},        // see ecp_supported_curves in ecp.c of mbedtls
    {"secp256k1", nullptr},        // see ecp_supported_curves in ecp.c of mbedtls
    {"secp224k1", nullptr},        // see ecp_supported_curves in ecp.c of mbedtls
    {"secp192k1", nullptr},        // see ecp_supported_curves in ecp.c of mbedtls
    {"brainpoolP512r1", nullptr},  // see ecp_supported_curves in ecp.c of mbedtls
    {"brainpoolP384r1", nullptr},  // see ecp_supported_curves in ecp.c of mbedtls
    {"brainpoolP256r1", nullptr},  // see ecp_supported_curves in ecp.c of mbedtls
    {nullptr, nullptr},            // end
};

#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
// Just like PACKET_peek_net_2() but with raw pointer
static inline unsigned int openssl_peek_net_2(const unsigned char *data) {
  return (static_cast<unsigned int>(*data) << 8U) | static_cast<unsigned int>(data[1]);
}

// Just like WPACKET_put_bytes__() but with raw pointer and without WPACKET_allocate_bytes
static inline void openssl_set_net_2(unsigned char *data, unsigned int length) {
  *data = static_cast<unsigned char>((length >> 8U) & 0xFFU);
  data[1] = static_cast<unsigned char>(length & 0xFFU);
}

#    if !defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
static inline BIGNUM *openssl_get_dh_point(const unsigned char *&input, size_t &left_size) {
  if (nullptr == input || left_size < 2) {
    return nullptr;
  }

  unsigned int point_size = openssl_peek_net_2(input);
  if (left_size < point_size + 2) {
    return nullptr;
  }

  BIGNUM *ret = BN_bin2bn(input + 2, static_cast<int>(point_size), nullptr);
  if (nullptr != ret) {
    input += 2 + point_size;
    left_size -= 2 + point_size;
  }

  return ret;
}

static inline bool openssl_put_dh_point(const BIGNUM *input, unsigned char *&output, size_t &left_size) {
  if (nullptr == output || nullptr == input) {
    return false;
  }

  unsigned int point_size = static_cast<unsigned int>(BN_num_bytes(input));
  if (left_size < 2 + point_size) {
    return false;
  }

  openssl_set_net_2(output, point_size);
  left_size -= 2;
  output += 2;

  BN_bn2bin(input, output);
  output += point_size;
  left_size -= point_size;
  return true;
}
#    endif

// see ec_list_element in ec_curve.c of openssl
static constexpr const int supported_dh_curves_openssl[] = {
    0,
#    ifdef NID_X25519
    NID_X25519,
#    else
    0,
#    endif
#    ifdef NID_X448
    NID_X448,
#    else
    0,
#    endif
#    ifdef NID_secp521r1
    NID_secp521r1,         // see nist_curves in ec_curve.c
    NID_secp384r1,         // see nist_curves in ec_curve.c
    NID_X9_62_prime256v1,  // see nist_curves in ec_curve.c
    NID_secp224r1,         // see nist_curves in ec_curve.c
    NID_X9_62_prime192v1,  // see nist_curves in ec_curve.c
#    else
    0,  0, 0, 0, 0,
#    endif
#    ifdef NID_secp256k1
    NID_secp256k1,  // see curve_list in ec_curve.c
    NID_secp224k1,  // see curve_list in ec_curve.c
    NID_secp192k1,  // see curve_list in ec_curve.c
#    else
    0,  0, 0,
#    endif
#    ifdef NID_brainpoolP512r1
    NID_brainpoolP512r1,  // see curve_list in ec_curve.c
    NID_brainpoolP384r1,  // see curve_list in ec_curve.c
    NID_brainpoolP256r1,  // see curve_list in ec_curve.c
#    else
    0,  0, 0,
#    endif
    -1,  // end
};

static_assert(sizeof(supported_dh_curves) / sizeof(supported_dh_curves[0]) ==
                  sizeof(supported_dh_curves_openssl) / sizeof(supported_dh_curves_openssl[0]),
              "size of supported_dh_curves and supported_dh_curves_openssl should be the same");

static inline void reset(EVP_PKEY *&pkey) {
  if (nullptr == pkey) {
    return;
  }

  EVP_PKEY_free(pkey);
  pkey = nullptr;
}

static inline void reset(EVP_PKEY_CTX *&ctx) {
  if (nullptr == ctx) {
    return;
  }

  EVP_PKEY_CTX_free(ctx);
  ctx = nullptr;
}

#    if !defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
static inline void reset(BIGNUM *&bn) {
  if (nullptr == bn) {
    return;
  }

  BN_free(bn);
  bn = nullptr;
}
#    endif

#    ifdef CRYPTO_USE_OPENSSL_WITH_OSSL_APIS
static inline void reset(OSSL_DECODER_CTX *&ctx) {
  if (nullptr == ctx) {
    return;
  }

  OSSL_DECODER_CTX_free(ctx);
  ctx = nullptr;
}

static inline void reset(OSSL_PARAM_BLD *&ossl_bld) {
  if (nullptr == ossl_bld) {
    return;
  }

  OSSL_PARAM_BLD_free(ossl_bld);
  ossl_bld = nullptr;
}

static inline void reset(OSSL_PARAM *&ossl) {
  if (nullptr == ossl) {
    return;
  }

  OSSL_PARAM_free(ossl);
  ossl = nullptr;
}
#    elif !defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
static inline void reset(DH *&dh) {
  if (nullptr == dh) {
    return;
  }

  DH_free(dh);
  dh = nullptr;
}
#    endif
/*
static inline void reset(EC_KEY *&ec_key) {
    if (nullptr == ec_key) {
        return;
    }

    EC_KEY_free(ec_key);
    ec_key = nullptr;
}

static inline void reset(EC_POINT *&point) {
    if (nullptr == point) {
        return;
    }

    EC_POINT_free(point);
    point = nullptr;
}

static inline void reset(BN_CTX *&bn) {
    if (nullptr == bn) {
        return;
    }

    BN_CTX_free(bn);
    bn = nullptr;
}
*/

static inline void reset(BIO *&bio) {
  if (nullptr == bio) {
    return;
  }

  BIO_free(bio);
  bio = nullptr;
}

template <class TPTR>
class openssl_raii {
  UTIL_DESIGN_PATTERN_NOMOVABLE(openssl_raii)
  UTIL_DESIGN_PATTERN_NOCOPYABLE(openssl_raii)

 public:
  inline explicit openssl_raii(TPTR *in) : data_(in) {}
  inline ~openssl_raii() { reset(); }

  inline void reset() { ATFRAMEWORK_UTILS_NAMESPACE_ID::crypto::details::reset(data_); }

  inline explicit operator bool() const { return data_ != nullptr; }

  inline const TPTR *operator->() const noexcept { return data_; }
  inline TPTR *operator->() noexcept { return data_; }

  inline const TPTR *get() const noexcept { return data_; }
  inline TPTR *get() noexcept { return data_; }

  inline const TPTR *&ref() const noexcept { return data_; }
  inline TPTR *&ref() noexcept { return data_; }

 private:
  TPTR *data_;
};

static bool get_ecdh_group_info(int group_id, int &curve_nid, unsigned int &gtype) {
  curve_nid = tls1_ec_group_id2nid(group_id, &gtype);
  return 0 != curve_nid;
}

static EVP_PKEY_CTX *initialize_pkey_ctx_by_group_id(int group_id, bool init_keygen, bool init_paramgen) {
  EVP_PKEY_CTX *ret = nullptr;
  unsigned int gtype = 0;
  int curve_nid = 0;
  if (!get_ecdh_group_info(group_id, curve_nid, gtype)) {
    return nullptr;
  }

  if (TLS_CURVE_CUSTOM == gtype) {
    // OpenSSL marks TLS groups backed by dedicated EVP key types as TLS_CURVE_CUSTOM
    // (X25519 in 1.1.0, X25519/X448 in 1.1.1+ and 3.x providers). These groups do not have
    // traditional EC domain parameters, so EVP_PKEY_paramgen_init() is intentionally skipped.
    ret = EVP_PKEY_CTX_new_id(curve_nid, nullptr);
  } else {
    ret = EVP_PKEY_CTX_new_id(EVP_PKEY_EC, nullptr);
  }

  if (nullptr == ret) {
    return nullptr;
  }

  if (init_keygen && EVP_PKEY_keygen_init(ret) <= 0) {
    reset(ret);
    return ret;
  }

  if (TLS_CURVE_CUSTOM != gtype && init_paramgen && EVP_PKEY_paramgen_init(ret) <= 0) {
    reset(ret);
    return ret;
  }

  if (TLS_CURVE_CUSTOM != gtype && (init_keygen || init_paramgen) &&
      EVP_PKEY_CTX_set_ec_paramgen_curve_nid(ret, curve_nid) <= 0) {
    reset(ret);
  }

  return ret;
}

static EVP_PKEY_CTX *initialize_pkey_ctx_by_pkey(EVP_PKEY *params_key, bool init_keygen, bool init_paramgen) {
  if (nullptr == params_key) {
    return nullptr;
  }

  EVP_PKEY_CTX *ret = EVP_PKEY_CTX_new(params_key, nullptr);
  if (nullptr == ret) {
    return nullptr;
  }

  if (init_keygen && EVP_PKEY_keygen_init(ret) <= 0) {
    reset(ret);
    return ret;
  }

  if (init_paramgen && EVP_PKEY_paramgen_init(ret) <= 0) {
    reset(ret);
    return ret;
  }

  return ret;
}

static EVP_PKEY_CTX *initialize_ecdh_keygen_ctx_by_group_id(int group_id) {
  unsigned int gtype = 0;
  int curve_nid = 0;
  if (!get_ecdh_group_info(group_id, curve_nid, gtype)) {
    return nullptr;
  }

  if (TLS_CURVE_CUSTOM == gtype) {
    // See initialize_pkey_ctx_by_group_id(): custom TLS groups keygen directly without paramgen.
    return initialize_pkey_ctx_by_group_id(group_id, true, false);
  }

  openssl_raii<EVP_PKEY_CTX> paramgen_ctx{initialize_pkey_ctx_by_group_id(group_id, false, true)};
  if (nullptr == paramgen_ctx.get()) {
    return nullptr;
  }

  openssl_raii<EVP_PKEY> params_key{nullptr};
  if (EVP_PKEY_paramgen(paramgen_ctx.get(), &params_key.ref()) <= 0 || nullptr == params_key.get()) {
    return nullptr;
  }

  return initialize_pkey_ctx_by_pkey(params_key.get(), true, false);
}

static EVP_PKEY *initialize_peer_pkey_by_group_id(int group_id, EVP_PKEY_CTX *keygen_ctx, const unsigned char *point,
                                                  size_t point_len) {
  unsigned int gtype = 0;
  int curve_nid = 0;
  if (nullptr == point || 0 == point_len || !get_ecdh_group_info(group_id, curve_nid, gtype)) {
    return nullptr;
  }

#    ifdef CRYPTO_DH_HAS_EVP_PKEY_RAW_PUBLIC_KEY
  if (TLS_CURVE_CUSTOM == gtype) {
    return EVP_PKEY_new_raw_public_key(curve_nid, nullptr, point, point_len);
  }
#    endif

  EVP_PKEY *ret = nullptr;
  if (nullptr == keygen_ctx || EVP_PKEY_keygen(keygen_ctx, &ret) <= 0 || nullptr == ret) {
    reset(ret);
    return nullptr;
  }

  if (crypto_dh_EVP_PKEY_set1_tls_encodedpoint(group_id, ret, point, point_len) <= 0) {
    reset(ret);
  }

  return ret;
}
#  endif

enum class kem_algorithm_id_t : int32_t {
  kInvalid = 0,
  kMlKem512 = 1,
  kMlKem768 = 2,
  kMlKem1024 = 3,
  kX25519MlKem768 = 4,
  kSecp256r1MlKem768 = 5,
  kSecp384r1MlKem1024 = 6,
};

#  ifdef OSSL_ML_KEM_1024_BITS
static constexpr uint16_t kMlKem1024ParameterBits = OSSL_ML_KEM_1024_BITS;
#  else
static constexpr uint16_t kMlKem1024ParameterBits = 1024;
#  endif

enum class ml_kem_param_set_t : uint16_t {
#  ifdef OSSL_ML_KEM_512_BITS
  kMlKem512 = OSSL_ML_KEM_512_BITS,
#  else
  kMlKem512 = 512,
#  endif
#  ifdef OSSL_ML_KEM_768_BITS
  kMlKem768 = OSSL_ML_KEM_768_BITS,
#  else
  kMlKem768 = 768,
#  endif
  kMlKem1024 = kMlKem1024ParameterBits,
};

// NIST FIPS 203 ML-KEM sizes (prefer upstream OpenSSL 3.5+ / BoringSSL macros when available).
#  if defined(OSSL_ML_KEM_SHARED_SECRET_BYTES)
static constexpr size_t kMlKemSharedSecretSize = OSSL_ML_KEM_SHARED_SECRET_BYTES;
#  elif defined(MLKEM_SHARED_SECRET_BYTES)
static constexpr size_t kMlKemSharedSecretSize = MLKEM_SHARED_SECRET_BYTES;
#  else
static constexpr size_t kMlKemSharedSecretSize = 32;
#  endif

#  if defined(OSSL_ML_KEM_512_PUBLIC_KEY_BYTES)
static constexpr size_t kMlKem512PublicKeySize = OSSL_ML_KEM_512_PUBLIC_KEY_BYTES;
#  else
static constexpr size_t kMlKem512PublicKeySize = 800;
#  endif
#  if defined(OSSL_ML_KEM_512_CIPHERTEXT_BYTES)
static constexpr size_t kMlKem512CiphertextSize = OSSL_ML_KEM_512_CIPHERTEXT_BYTES;
#  else
static constexpr size_t kMlKem512CiphertextSize = 768;
#  endif

#  if defined(OSSL_ML_KEM_768_PUBLIC_KEY_BYTES)
static constexpr size_t kMlKem768PublicKeySize = OSSL_ML_KEM_768_PUBLIC_KEY_BYTES;
#  elif defined(MLKEM768_PUBLIC_KEY_BYTES)
static constexpr size_t kMlKem768PublicKeySize = MLKEM768_PUBLIC_KEY_BYTES;
#  else
static constexpr size_t kMlKem768PublicKeySize = 1184;
#  endif
#  if defined(OSSL_ML_KEM_768_CIPHERTEXT_BYTES)
static constexpr size_t kMlKem768CiphertextSize = OSSL_ML_KEM_768_CIPHERTEXT_BYTES;
#  elif defined(MLKEM768_CIPHERTEXT_BYTES)
static constexpr size_t kMlKem768CiphertextSize = MLKEM768_CIPHERTEXT_BYTES;
#  else
static constexpr size_t kMlKem768CiphertextSize = 1088;
#  endif

#  if defined(OSSL_ML_KEM_1024_PUBLIC_KEY_BYTES)
static constexpr size_t kMlKem1024PublicKeySize = OSSL_ML_KEM_1024_PUBLIC_KEY_BYTES;
#  elif defined(MLKEM1024_PUBLIC_KEY_BYTES)
static constexpr size_t kMlKem1024PublicKeySize = MLKEM1024_PUBLIC_KEY_BYTES;
#  else
static constexpr size_t kMlKem1024PublicKeySize = 1568;
#  endif
#  if defined(OSSL_ML_KEM_1024_CIPHERTEXT_BYTES)
static constexpr size_t kMlKem1024CiphertextSize = OSSL_ML_KEM_1024_CIPHERTEXT_BYTES;
#  elif defined(MLKEM1024_CIPHERTEXT_BYTES)
static constexpr size_t kMlKem1024CiphertextSize = MLKEM1024_CIPHERTEXT_BYTES;
#  else
static constexpr size_t kMlKem1024CiphertextSize = 1568;
#  endif

// Classical ECDH component sizes for hybrid KEMs (RFC 7748 X25519; SEC 1 uncompressed point 0x04 || X || Y).
#  if defined(X25519_PUBLIC_VALUE_LEN)
static constexpr size_t kX25519PublicKeySize = X25519_PUBLIC_VALUE_LEN;
#  else
static constexpr size_t kX25519PublicKeySize = 32;
#  endif
#  if defined(X25519_SHARED_KEY_LEN)
static constexpr size_t kX25519SharedSecretSize = X25519_SHARED_KEY_LEN;
#  else
static constexpr size_t kX25519SharedSecretSize = 32;
#  endif
static constexpr size_t kEcUncompressedPointPrefixSize = 1;
static constexpr size_t kSecp256r1SharedSecretSize = 32;
static constexpr size_t kSecp256r1PublicKeySize = kEcUncompressedPointPrefixSize + (2 * kSecp256r1SharedSecretSize);
static constexpr size_t kSecp384r1SharedSecretSize = 48;
static constexpr size_t kSecp384r1PublicKeySize = kEcUncompressedPointPrefixSize + (2 * kSecp384r1SharedSecretSize);

// IANA TLS Supported Groups (NamedGroup) code points (RFC 10024 / IANA TLS Parameters).
// crypto_dh.cpp only links against libcrypto, so we do not pull <openssl/ssl.h> for SSL_GROUP_*.
static constexpr uint16_t kTlsGroupIdMlKem512 = 0x0200;
static constexpr uint16_t kTlsGroupIdMlKem768 = 0x0201;
static constexpr uint16_t kTlsGroupIdMlKem1024 = 0x0202;
static constexpr uint16_t kTlsGroupIdSecp256r1MlKem768 = 0x11EB;
static constexpr uint16_t kTlsGroupIdX25519MlKem768 = 0x11EC;
static constexpr uint16_t kTlsGroupIdSecp384r1MlKem1024 = 0x11ED;

// OpenSSL provider algorithm names for EVP_PKEY_CTX_new_from_name() (prefer <openssl/obj_mac.h> macros when defined).
#  if defined(LN_ML_KEM_512)
static constexpr const char *kOpenSslKemNameMlKem512 = LN_ML_KEM_512;
#  else
static constexpr const char *kOpenSslKemNameMlKem512 = "ML-KEM-512";
#  endif
#  if defined(LN_ML_KEM_768)
static constexpr const char *kOpenSslKemNameMlKem768 = LN_ML_KEM_768;
#  else
static constexpr const char *kOpenSslKemNameMlKem768 = "ML-KEM-768";
#  endif
#  if defined(LN_ML_KEM_1024)
static constexpr const char *kOpenSslKemNameMlKem1024 = LN_ML_KEM_1024;
#  else
static constexpr const char *kOpenSslKemNameMlKem1024 = "ML-KEM-1024";
#  endif
#  if defined(SN_X25519MLKEM768)
static constexpr const char *kOpenSslKemNameX25519MlKem768 = SN_X25519MLKEM768;
#  else
static constexpr const char *kOpenSslKemNameX25519MlKem768 = "X25519MLKEM768";
#  endif
static constexpr const char *kOpenSslKemNameSecp256r1MlKem768 = "SecP256r1MLKEM768";
static constexpr const char *kOpenSslKemNameSecp384r1MlKem1024 = "SecP384r1MLKEM1024";

#  if defined(CRYPTO_DH_HAS_KEM_BACKEND)
// Framed KEM ServerKeyExchange header: [1B curve type][2B TLS NamedGroup ID][2B encapsulation key length].
static constexpr size_t kKemHeaderCurveTypeSize = 1;
static constexpr size_t kKemHeaderGroupIdSize = 2;
static constexpr size_t kKemHeaderKeyLengthSize = 2;
static constexpr size_t kKemServerKeyExchangeHeaderSize =
    kKemHeaderCurveTypeSize + kKemHeaderGroupIdSize + kKemHeaderKeyLengthSize;
#  endif

#  if defined(CRYPTO_DH_HAS_LIBRESSL_MLKEM)
static constexpr int libressl_mlkem_rank(ml_kem_param_set_t param_set) noexcept {
  return (ml_kem_param_set_t::kMlKem768 == param_set)
             ? MLKEM768_RANK
             : ((ml_kem_param_set_t::kMlKem1024 == param_set) ? MLKEM1024_RANK : 0);
}

// Route deallocation back into libcrypto so Windows DLL builds with mismatched CRTs free on the allocating heap.
static void libressl_mlkem_free(void *ptr) noexcept { OPENSSL_free(ptr); }
#  endif

struct kem_aliases_t {
  explicit constexpr kem_aliases_t(const char *first, const char *second = nullptr, const char *third = nullptr,
                                   const char *fourth = nullptr)
      : names{first, second, third, fourth} {}

  const char *names[4];
};

struct kem_algorithm_info_t {
  const char *canonical_name;
  const char *aliases[4];
  const char *openssl_name;
  size_t public_key_size;
  size_t ciphertext_size;
  size_t shared_secret_size;
  size_t classical_public_size;
  size_t classical_secret_size;
  size_t pq_public_size;
  size_t pq_ciphertext_size;
  size_t pq_secret_size;
  kem_algorithm_id_t id;
  int classical_ec_nid;
  uint16_t tls_group_id;
  ml_kem_param_set_t pq_param_set;
  bool classical_first;

  constexpr kem_algorithm_info_t(kem_algorithm_id_t in_id, uint16_t in_tls_group_id, const char *in_canonical_name,
                                 const kem_aliases_t &in_aliases, const char *in_openssl_name, int in_classical_ec_nid,
                                 size_t in_classical_public_size, size_t in_classical_secret_size,
                                 size_t in_pq_public_size, size_t in_pq_ciphertext_size, size_t in_pq_secret_size,
                                 bool in_classical_first, ml_kem_param_set_t in_pq_param_set) noexcept
      : canonical_name(in_canonical_name),
        aliases{in_aliases.names[0], in_aliases.names[1], in_aliases.names[2], in_aliases.names[3]},
        openssl_name(in_openssl_name),
        public_key_size(in_classical_public_size + in_pq_public_size),
        ciphertext_size(in_classical_public_size + in_pq_ciphertext_size),
        shared_secret_size(in_classical_secret_size + in_pq_secret_size),
        classical_public_size(in_classical_public_size),
        classical_secret_size(in_classical_secret_size),
        pq_public_size(in_pq_public_size),
        pq_ciphertext_size(in_pq_ciphertext_size),
        pq_secret_size(in_pq_secret_size),
        id(in_id),
        classical_ec_nid(in_classical_ec_nid),
        tls_group_id(in_tls_group_id),
        pq_param_set(in_pq_param_set),
        classical_first(in_classical_first) {}
};

// Ordered by default preference (balancing performance and security per RFC 10024 / NIST FIPS 203 / OpenSSL 3.5):
// 1. Hybrid ML-KEM (classical ECDH + post-quantum ML-KEM defense-in-depth):
//    - x25519mlkem768    : fastest hybrid, NIST Level 3 PQ + X25519 (industry default)
//    - secp256r1mlkem768 : NIST P-256 + ML-KEM-768 (FIPS-aligned Level 3 hybrid)
//    - secp384r1mlkem1024: NIST P-384 + ML-KEM-1024 (Level 5 / CNSA 2.0 hybrid)
// 2. Pure ML-KEM (NIST FIPS 203):
//    - ml-kem-768        : FIPS 203 recommended default parameter set (NIST Level 3)
//    - ml-kem-1024       : NIST Level 5 / CNSA 2.0
//    - ml-kem-512        : NIST Level 1 (placed last among KEMs to avoid trading security margin for speed)
static constexpr const kem_algorithm_info_t supported_kem_algorithms[] = {
    {
        kem_algorithm_id_t::kX25519MlKem768,
        kTlsGroupIdX25519MlKem768,
        "x25519mlkem768",
        kem_aliases_t{"x25519-ml-kem-768", "x25519-mlkem768"},
        kOpenSslKemNameX25519MlKem768,
#  ifdef NID_X25519
        NID_X25519,
#  else
        0,
#  endif
        kX25519PublicKeySize,
        kX25519SharedSecretSize,
        kMlKem768PublicKeySize,
        kMlKem768CiphertextSize,
        kMlKemSharedSecretSize,
        false,
        ml_kem_param_set_t::kMlKem768,
    },
    {
        kem_algorithm_id_t::kSecp256r1MlKem768,
        kTlsGroupIdSecp256r1MlKem768,
        "secp256r1mlkem768",
        kem_aliases_t{"secp256r1-ml-kem-768", "secp256r1-mlkem768", "p-256-ml-kem-768", "p256mlkem768"},
        kOpenSslKemNameSecp256r1MlKem768,
#  ifdef NID_X9_62_prime256v1
        NID_X9_62_prime256v1,
#  else
        0,
#  endif
        kSecp256r1PublicKeySize,
        kSecp256r1SharedSecretSize,
        kMlKem768PublicKeySize,
        kMlKem768CiphertextSize,
        kMlKemSharedSecretSize,
        true,
        ml_kem_param_set_t::kMlKem768,
    },
    {
        kem_algorithm_id_t::kSecp384r1MlKem1024,
        kTlsGroupIdSecp384r1MlKem1024,
        "secp384r1mlkem1024",
        kem_aliases_t{"secp384r1-ml-kem-1024", "secp384r1-mlkem1024", "p-384-ml-kem-1024", "p384mlkem1024"},
        kOpenSslKemNameSecp384r1MlKem1024,
#  ifdef NID_secp384r1
        NID_secp384r1,
#  else
        0,
#  endif
        kSecp384r1PublicKeySize,
        kSecp384r1SharedSecretSize,
        kMlKem1024PublicKeySize,
        kMlKem1024CiphertextSize,
        kMlKemSharedSecretSize,
        true,
        ml_kem_param_set_t::kMlKem1024,
    },
    {
        kem_algorithm_id_t::kMlKem768,
        kTlsGroupIdMlKem768,
        "ml-kem-768",
        kem_aliases_t{"mlkem768"},
        kOpenSslKemNameMlKem768,
        0,
        0,
        0,
        kMlKem768PublicKeySize,
        kMlKem768CiphertextSize,
        kMlKemSharedSecretSize,
        false,
        ml_kem_param_set_t::kMlKem768,
    },
    {
        kem_algorithm_id_t::kMlKem1024,
        kTlsGroupIdMlKem1024,
        "ml-kem-1024",
        kem_aliases_t{"mlkem1024"},
        kOpenSslKemNameMlKem1024,
        0,
        0,
        0,
        kMlKem1024PublicKeySize,
        kMlKem1024CiphertextSize,
        kMlKemSharedSecretSize,
        false,
        ml_kem_param_set_t::kMlKem1024,
    },
    {
        kem_algorithm_id_t::kMlKem512,
        kTlsGroupIdMlKem512,
        "ml-kem-512",
        kem_aliases_t{"mlkem512"},
        kOpenSslKemNameMlKem512,
        0,
        0,
        0,
        kMlKem512PublicKeySize,
        kMlKem512CiphertextSize,
        kMlKemSharedSecretSize,
        false,
        ml_kem_param_set_t::kMlKem512,
    },
};

static const kem_algorithm_info_t *find_kem_by_name(const char *name, size_t name_size) {
  if (nullptr == name || 0 == name_size) {
    return nullptr;
  }

  for (const auto &info : supported_kem_algorithms) {
    if (strlen(info.canonical_name) == name_size &&
        0 == UTIL_STRFUNC_STRNCASE_CMP(name, info.canonical_name, name_size)) {
      return &info;
    }
    for (const char *alias : info.aliases) {
      if (nullptr != alias && strlen(alias) == name_size && 0 == UTIL_STRFUNC_STRNCASE_CMP(name, alias, name_size)) {
        return &info;
      }
    }
  }
  return nullptr;
}

#  if defined(CRYPTO_DH_HAS_KEM_BACKEND)
static const kem_algorithm_info_t *find_kem_by_id(int32_t kem_id) {
  for (const auto &info : supported_kem_algorithms) {
    if (static_cast<int32_t>(info.id) == kem_id) {
      return &info;
    }
  }
  return nullptr;
}

static const kem_algorithm_info_t *find_kem_by_tls_group_id(uint16_t tls_group_id) {
  for (const auto &info : supported_kem_algorithms) {
    if (info.tls_group_id == tls_group_id) {
      return &info;
    }
  }
  return nullptr;
}
#  endif

static inline void secure_clear_vector(std::vector<unsigned char> &buffer) noexcept {
  if (!buffer.empty()) {
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
    mbedtls_platform_zeroize(buffer.data(), buffer.size());
#  else
    OPENSSL_cleanse(buffer.data(), buffer.size());
#  endif
    buffer.clear();
  }
}

#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
static inline void clear_kem_context(dh::dh_context_t &context) {
  reset(context.openssl_kem_pkey_);
#    if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM768)
  if (context.boringssl_mlkem768_priv_) {
    OPENSSL_cleanse(context.boringssl_mlkem768_priv_.get(), sizeof(struct MLKEM768_private_key));
    context.boringssl_mlkem768_priv_.reset();
  }
#    endif
#    if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM1024)
  if (context.boringssl_mlkem1024_priv_) {
    OPENSSL_cleanse(context.boringssl_mlkem1024_priv_.get(), sizeof(struct MLKEM1024_private_key));
    context.boringssl_mlkem1024_priv_.reset();
  }
#    endif
#    if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM)
  OPENSSL_cleanse(context.boringssl_x25519_priv_, sizeof(context.boringssl_x25519_priv_));
  context.boringssl_has_x25519_priv_ = false;
#    endif
#    if defined(CRYPTO_DH_HAS_LIBRESSL_MLKEM)
  if (nullptr != context.libressl_kem_priv_) {
    MLKEM_private_key_free(context.libressl_kem_priv_);
    context.libressl_kem_priv_ = nullptr;
  }
#    endif
  secure_clear_vector(context.kem_self_public_key_);
  secure_clear_vector(context.kem_peer_public_key_);
  secure_clear_vector(context.kem_peer_ciphertext_);
  secure_clear_vector(context.kem_shared_secret_);
}
#  endif

#  if defined(CRYPTO_DH_HAS_OPENSSL_EVP_KEM)
static EVP_PKEY *openssl_kem_import_peer_public_key(const kem_algorithm_info_t &info,
                                                    const unsigned char *peer_public_key, size_t peer_public_key_size) {
  if (nullptr == peer_public_key || peer_public_key_size != info.public_key_size) {
    return nullptr;
  }

  openssl_raii<OSSL_PARAM_BLD> param_builder{OSSL_PARAM_BLD_new()};
  if (nullptr == param_builder.get() || !OSSL_PARAM_BLD_push_octet_string(param_builder.get(), OSSL_PKEY_PARAM_PUB_KEY,
                                                                          peer_public_key, peer_public_key_size)) {
    return nullptr;
  }

  openssl_raii<OSSL_PARAM> params{OSSL_PARAM_BLD_to_param(param_builder.get())};
  if (nullptr == params.get()) {
    return nullptr;
  }

  openssl_raii<EVP_PKEY_CTX> fromdata_ctx{EVP_PKEY_CTX_new_from_name(nullptr, info.openssl_name, nullptr)};
  if (nullptr == fromdata_ctx.get() || EVP_PKEY_fromdata_init(fromdata_ctx.get()) <= 0) {
    return nullptr;
  }

  EVP_PKEY *peer_pkey = nullptr;
  if (EVP_PKEY_fromdata(fromdata_ctx.get(), &peer_pkey, EVP_PKEY_PUBLIC_KEY, params.get()) <= 0 ||
      nullptr == peer_pkey) {
    reset(peer_pkey);
    return nullptr;
  }

  return peer_pkey;
}
#  endif

#  if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM) || defined(CRYPTO_DH_HAS_LIBRESSL_MLKEM)
static bool kem_classical_ecdh_generate(int classical_ec_nid, size_t expected_public_size, EVP_PKEY *&out_pkey,
                                        unsigned char *out_public_key) {
  int group_id = tls1_nid2group_id(classical_ec_nid);
  if (0 == group_id || nullptr == out_public_key) {
    return false;
  }

  openssl_raii<EVP_PKEY_CTX> keygen_ctx{initialize_ecdh_keygen_ctx_by_group_id(group_id)};
  if (nullptr == keygen_ctx.get()) {
    return false;
  }

  EVP_PKEY *pkey = nullptr;
  if (EVP_PKEY_keygen(keygen_ctx.get(), &pkey) <= 0 || nullptr == pkey) {
    reset(pkey);
    return false;
  }

  unsigned char *encoded = nullptr;
  size_t encoded_size = crypto_dh_EVP_PKEY_get1_tls_encodedpoint(group_id, pkey, &encoded);
  if (nullptr == encoded || encoded_size != expected_public_size) {
    if (nullptr != encoded) {
      OPENSSL_free(encoded);
    }
    reset(pkey);
    return false;
  }

  memcpy(out_public_key, encoded, encoded_size);
  OPENSSL_free(encoded);
  out_pkey = pkey;
  return true;
}

static bool kem_classical_ecdh_derive(int classical_ec_nid, EVP_PKEY *self_pkey, const unsigned char *peer_public_key,
                                      size_t peer_public_key_size, size_t expected_secret_size,
                                      unsigned char *out_secret) {
  int group_id = tls1_nid2group_id(classical_ec_nid);
  if (0 == group_id || nullptr == self_pkey || nullptr == peer_public_key || nullptr == out_secret) {
    return false;
  }

  openssl_raii<EVP_PKEY_CTX> keygen_ctx{initialize_ecdh_keygen_ctx_by_group_id(group_id)};
  if (nullptr == keygen_ctx.get()) {
    return false;
  }

  openssl_raii<EVP_PKEY> peer_pkey{
      initialize_peer_pkey_by_group_id(group_id, keygen_ctx.get(), peer_public_key, peer_public_key_size)};
  if (nullptr == peer_pkey.get()) {
    return false;
  }

  openssl_raii<EVP_PKEY_CTX> derive_ctx{EVP_PKEY_CTX_new(self_pkey, nullptr)};
  if (nullptr == derive_ctx.get() || EVP_PKEY_derive_init(derive_ctx.get()) <= 0 ||
      EVP_PKEY_derive_set_peer(derive_ctx.get(), peer_pkey.get()) <= 0) {
    return false;
  }

  size_t secret_size = 0;
  if (EVP_PKEY_derive(derive_ctx.get(), nullptr, &secret_size) <= 0 || secret_size != expected_secret_size) {
    return false;
  }

  if (EVP_PKEY_derive(derive_ctx.get(), out_secret, &secret_size) <= 0 || secret_size != expected_secret_size) {
    OPENSSL_cleanse(out_secret, expected_secret_size);
    return false;
  }

  // Reject all-zero classical shared secret (RFC 7748 contributory check).
  unsigned char nonzero_acc = 0;
  for (size_t i = 0; i < secret_size; ++i) {
    nonzero_acc |= out_secret[i];
  }
  if (0 == nonzero_acc) {
    OPENSSL_cleanse(out_secret, expected_secret_size);
    return false;
  }

  return true;
}

static bool kem_classical_ecdh_validate_peer_public_key(int classical_ec_nid, const unsigned char *peer_public_key,
                                                        size_t peer_public_key_size) {
  int group_id = tls1_nid2group_id(classical_ec_nid);
  if (0 == group_id || nullptr == peer_public_key || 0 == peer_public_key_size) {
    return false;
  }
  openssl_raii<EVP_PKEY_CTX> keygen_ctx{initialize_ecdh_keygen_ctx_by_group_id(group_id)};
  if (nullptr == keygen_ctx.get()) {
    return false;
  }
  openssl_raii<EVP_PKEY> peer_pkey{
      initialize_peer_pkey_by_group_id(group_id, keygen_ctx.get(), peer_public_key, peer_public_key_size)};
  return nullptr != peer_pkey.get();
}
#  endif

static bool is_kem_algorithm_supported(const kem_algorithm_info_t &info) {
#  if defined(CRYPTO_DH_HAS_OPENSSL_EVP_KEM)
  ERR_set_mark();
  bool supported = false;
  do {
    openssl_raii<EVP_PKEY_CTX> keygen_ctx{EVP_PKEY_CTX_new_from_name(nullptr, info.openssl_name, nullptr)};
    if (nullptr == keygen_ctx.get() || EVP_PKEY_keygen_init(keygen_ctx.get()) <= 0) {
      break;
    }
    openssl_raii<EVP_PKEY> test_key{nullptr};
    if (EVP_PKEY_keygen(keygen_ctx.get(), &test_key.ref()) <= 0 || nullptr == test_key.get()) {
      break;
    }
    unsigned char *encoded = nullptr;
    size_t encoded_size = EVP_PKEY_get1_encoded_public_key(test_key.get(), &encoded);
    if (nullptr == encoded || encoded_size != info.public_key_size) {
      if (nullptr != encoded) {
        OPENSSL_free(encoded);
      }
      break;
    }
    OPENSSL_free(encoded);
    supported = true;
  } while (false);
  ERR_pop_to_mark();
  return supported;
#  elif defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM)
  bool pq_ok = false;
#    if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM768)
  if (ml_kem_param_set_t::kMlKem768 == info.pq_param_set) {
    pq_ok = true;
  }
#    endif
#    if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM1024)
  if (ml_kem_param_set_t::kMlKem1024 == info.pq_param_set) {
    pq_ok = true;
  }
#    endif
  if (!pq_ok) {
    return false;
  }
  if (0 == info.classical_public_size) {
    return true;
  }
#    ifdef NID_X25519
  if (NID_X25519 == info.classical_ec_nid) {
    return true;
  }
#    endif
  if (0 == info.classical_ec_nid) {
    return false;
  }
  int group_id = tls1_nid2group_id(info.classical_ec_nid);
  if (0 == group_id) {
    return false;
  }
  openssl_raii<EVP_PKEY_CTX> keygen_ctx{initialize_ecdh_keygen_ctx_by_group_id(group_id)};
  return nullptr != keygen_ctx.get();
#  elif defined(CRYPTO_DH_HAS_LIBRESSL_MLKEM)
  if (0 == libressl_mlkem_rank(info.pq_param_set)) {
    return false;
  }
  if (0 == info.classical_public_size) {
    return true;
  }
  if (0 == info.classical_ec_nid) {
    return false;
  }
  int group_id = tls1_nid2group_id(info.classical_ec_nid);
  if (0 == group_id) {
    return false;
  }
  openssl_raii<EVP_PKEY_CTX> keygen_ctx{initialize_ecdh_keygen_ctx_by_group_id(group_id)};
  return nullptr != keygen_ctx.get();
#  else
  COMPILER_UNUSED(info);
  return false;
#  endif
}

#  if defined(CRYPTO_DH_HAS_KEM_BACKEND)
static bool kem_validate_peer_public_key(const kem_algorithm_info_t &info, const unsigned char *peer_public_key,
                                         size_t peer_public_key_size) {
  if (nullptr == peer_public_key || peer_public_key_size != info.public_key_size) {
    return false;
  }
#    if defined(CRYPTO_DH_HAS_OPENSSL_EVP_KEM)
  openssl_raii<EVP_PKEY> peer_pkey{openssl_kem_import_peer_public_key(info, peer_public_key, peer_public_key_size)};
  if (nullptr == peer_pkey.get()) {
    return false;
  }
  openssl_raii<EVP_PKEY_CTX> encap_ctx{EVP_PKEY_CTX_new_from_pkey(nullptr, peer_pkey.get(), nullptr)};
  return nullptr != encap_ctx.get() && EVP_PKEY_encapsulate_init(encap_ctx.get(), nullptr) > 0;
#    elif defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM)
  const unsigned char *pq_pub = info.classical_first ? (peer_public_key + info.classical_public_size) : peer_public_key;
  const unsigned char *classical_pub = info.classical_first ? peer_public_key : (peer_public_key + info.pq_public_size);
  if (info.classical_public_size > 0 && NID_X25519 != info.classical_ec_nid &&
      !kem_classical_ecdh_validate_peer_public_key(info.classical_ec_nid, classical_pub, info.classical_public_size)) {
    return false;
  }
  CBS cbs;
  CBS_init(&cbs, pq_pub, info.pq_public_size);
#      if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM768)
  if (ml_kem_param_set_t::kMlKem768 == info.pq_param_set) {
    std::unique_ptr<struct MLKEM768_public_key> parsed_pub = gsl::make_unique<struct MLKEM768_public_key>();
    return parsed_pub && 1 == MLKEM768_parse_public_key(parsed_pub.get(), &cbs);
  }
#      endif
#      if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM1024)
  if (ml_kem_param_set_t::kMlKem1024 == info.pq_param_set) {
    std::unique_ptr<struct MLKEM1024_public_key> parsed_pub = gsl::make_unique<struct MLKEM1024_public_key>();
    return parsed_pub && 1 == MLKEM1024_parse_public_key(parsed_pub.get(), &cbs);
  }
#      endif
  return false;
#    elif defined(CRYPTO_DH_HAS_LIBRESSL_MLKEM)
  const unsigned char *pq_pub = info.classical_first ? (peer_public_key + info.classical_public_size) : peer_public_key;
  const unsigned char *classical_pub = info.classical_first ? peer_public_key : (peer_public_key + info.pq_public_size);
  if (info.classical_public_size > 0 &&
      !kem_classical_ecdh_validate_peer_public_key(info.classical_ec_nid, classical_pub, info.classical_public_size)) {
    return false;
  }
  int rank = libressl_mlkem_rank(info.pq_param_set);
  if (0 == rank) {
    return false;
  }
  MLKEM_public_key *parsed_pub = MLKEM_public_key_new(rank);
  if (nullptr == parsed_pub) {
    return false;
  }
  bool ok = 1 == MLKEM_parse_public_key(parsed_pub, pq_pub, info.pq_public_size);
  MLKEM_public_key_free(parsed_pub);
  return ok;
#    else
  return false;
#    endif
}

static bool kem_has_self_private_key(const kem_algorithm_info_t &info, const dh::dh_context_t &context) {
#    if defined(CRYPTO_DH_HAS_OPENSSL_EVP_KEM)
  COMPILER_UNUSED(info);
  return nullptr != context.openssl_kem_pkey_;
#    elif defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM)
  bool has_pq = false;
#      if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM768)
  if (ml_kem_param_set_t::kMlKem768 == info.pq_param_set && context.boringssl_mlkem768_priv_) {
    has_pq = true;
  }
#      endif
#      if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM1024)
  if (ml_kem_param_set_t::kMlKem1024 == info.pq_param_set && context.boringssl_mlkem1024_priv_) {
    has_pq = true;
  }
#      endif
  if (!has_pq) {
    return false;
  }
  if (0 == info.classical_public_size) {
    return true;
  }
#      ifdef NID_X25519
  if (NID_X25519 == info.classical_ec_nid) {
    return context.boringssl_has_x25519_priv_;
  }
#      endif
  return nullptr != context.openssl_kem_pkey_;
#    elif defined(CRYPTO_DH_HAS_LIBRESSL_MLKEM)
  if (nullptr == context.libressl_kem_priv_) {
    return false;
  }
  if (0 == info.classical_public_size) {
    return true;
  }
  return nullptr != context.openssl_kem_pkey_;
#    else
  COMPILER_UNUSED(info);
  COMPILER_UNUSED(context);
  return false;
#    endif
}

#    if defined(CRYPTO_DH_HAS_OPENSSL_EVP_KEM)
// OpenSSL 3.5+ (and 3.0+ KEM providers): native EVP_PKEY_KEM handles both pure FIPS 203
// ML-KEM and RFC 10024 hybrid wire/secret concatenation directly.
static dh::error_code_t kem_generate_keypair_backend(dh &self, const kem_algorithm_info_t &kem_info,
                                                     dh::dh_context_t &dh_context,
                                                     std::vector<unsigned char> &public_key) {
  openssl_raii<EVP_PKEY_CTX> keygen_ctx{EVP_PKEY_CTX_new_from_name(nullptr, kem_info.openssl_name, nullptr)};
  if (nullptr == keygen_ctx.get() || EVP_PKEY_keygen_init(keygen_ctx.get()) <= 0) {
    return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateKey);
  }

  openssl_raii<EVP_PKEY> pkey{nullptr};
  if (EVP_PKEY_keygen(keygen_ctx.get(), &pkey.ref()) <= 0 || nullptr == pkey.get()) {
    return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateKey);
  }

  // Export raw wire-format encapsulation key (pure ek, or hybrid concatenation per RFC 10024).
  unsigned char *encoded_pub = nullptr;
  size_t encoded_pub_size = EVP_PKEY_get1_encoded_public_key(pkey.get(), &encoded_pub);
  auto release_encoded = gsl::finally([encoded_pub] { OPENSSL_free(encoded_pub); });
  if (nullptr == encoded_pub || encoded_pub_size != kem_info.public_key_size) {
    return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateKey);
  }

  public_key.assign(encoded_pub, encoded_pub + encoded_pub_size);
  dh_context.kem_self_public_key_ = public_key;
  dh_context.openssl_kem_pkey_ = std::exchange(pkey.ref(), nullptr);
  return setup_errorno(self, 0, dh::error_code_t::kOk);
}

static dh::error_code_t kem_encapsulate_backend(dh &self, const kem_algorithm_info_t &kem_info,
                                                const unsigned char *peer_public_key, size_t peer_public_key_size,
                                                std::vector<unsigned char> &ciphertext,
                                                std::vector<unsigned char> &shared_secret) {
  // Import peer's raw encapsulation key via OSSL_PKEY_PARAM_PUB_KEY.
  openssl_raii<EVP_PKEY> peer_pkey{openssl_kem_import_peer_public_key(kem_info, peer_public_key, peer_public_key_size)};
  if (nullptr == peer_pkey.get()) {
    return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhReadKey);
  }

  openssl_raii<EVP_PKEY_CTX> encap_ctx{EVP_PKEY_CTX_new_from_pkey(nullptr, peer_pkey.get(), nullptr)};
  if (nullptr == encap_ctx.get() || EVP_PKEY_encapsulate_init(encap_ctx.get(), nullptr) <= 0) {
    return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateSecret);
  }

  // Query output sizes first and verify they match the expected algorithm wire layout.
  size_t ct_size = 0;
  size_t ss_size = 0;
  if (EVP_PKEY_encapsulate(encap_ctx.get(), nullptr, &ct_size, nullptr, &ss_size) <= 0 ||
      ct_size != kem_info.ciphertext_size || ss_size != kem_info.shared_secret_size) {
    return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateSecret);
  }

  ciphertext.resize(ct_size, 0);
  shared_secret.resize(ss_size, 0);
  if (EVP_PKEY_encapsulate(encap_ctx.get(), ciphertext.data(), &ct_size, shared_secret.data(), &ss_size) <= 0 ||
      ct_size != kem_info.ciphertext_size || ss_size != kem_info.shared_secret_size) {
    ciphertext.clear();
    secure_clear_vector(shared_secret);
    return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateSecret);
  }
  ciphertext.resize(ct_size);
  shared_secret.resize(ss_size);
  return setup_errorno(self, 0, dh::error_code_t::kOk);
}

static dh::error_code_t kem_decapsulate_backend(dh &self, const kem_algorithm_info_t &kem_info,
                                                dh::dh_context_t &dh_context, const unsigned char *ciphertext,
                                                size_t ciphertext_size, std::vector<unsigned char> &shared_secret) {
  openssl_raii<EVP_PKEY_CTX> decap_ctx{EVP_PKEY_CTX_new_from_pkey(nullptr, dh_context.openssl_kem_pkey_, nullptr)};
  if (nullptr == decap_ctx.get() || EVP_PKEY_decapsulate_init(decap_ctx.get(), nullptr) <= 0) {
    return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateSecret);
  }

  // Query shared-secret size before decapsulating; FIPS 203 implicit rejection returns a pseudorandom secret on tamper.
  size_t ss_size = 0;
  if (EVP_PKEY_decapsulate(decap_ctx.get(), nullptr, &ss_size, ciphertext, ciphertext_size) <= 0 ||
      ss_size != kem_info.shared_secret_size) {
    return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateSecret);
  }

  shared_secret.resize(ss_size, 0);
  if (EVP_PKEY_decapsulate(decap_ctx.get(), shared_secret.data(), &ss_size, ciphertext, ciphertext_size) <= 0 ||
      ss_size != kem_info.shared_secret_size) {
    secure_clear_vector(shared_secret);
    return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateSecret);
  }
  shared_secret.resize(ss_size);
  return setup_errorno(self, 0, dh::error_code_t::kOk);
}

#    elif defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM)
// BoringSSL <openssl/mlkem.h>: composes ML-KEM-768/1024 with X25519 or NIST ECDH
// according to RFC 10024 slice ordering (`classical_first` = false for X25519MLKEM768, true for P-256/P-384).
static dh::error_code_t kem_generate_keypair_backend(dh &self, const kem_algorithm_info_t &kem_info,
                                                     dh::dh_context_t &dh_context,
                                                     std::vector<unsigned char> &public_key) {
  public_key.resize(kem_info.public_key_size, 0);
  unsigned char *pq_pub_ptr =
      kem_info.classical_first ? (public_key.data() + kem_info.classical_public_size) : public_key.data();
  unsigned char *classical_pub_ptr =
      kem_info.classical_first ? public_key.data() : (public_key.data() + kem_info.pq_public_size);

  // Generate post-quantum ML-KEM keypair.
  bool pq_generated = false;
#      if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM768)
  if (ml_kem_param_set_t::kMlKem768 == kem_info.pq_param_set) {
    dh_context.boringssl_mlkem768_priv_ = gsl::make_unique<struct MLKEM768_private_key>();
    MLKEM768_generate_key(pq_pub_ptr, nullptr, dh_context.boringssl_mlkem768_priv_.get());
    pq_generated = true;
  }
#      endif
#      if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM1024)
  if (ml_kem_param_set_t::kMlKem1024 == kem_info.pq_param_set) {
    dh_context.boringssl_mlkem1024_priv_ = gsl::make_unique<struct MLKEM1024_private_key>();
    MLKEM1024_generate_key(pq_pub_ptr, nullptr, dh_context.boringssl_mlkem1024_priv_.get());
    pq_generated = true;
  }
#      endif
  if (!pq_generated) {
    public_key.clear();
    clear_kem_context(dh_context);
    return setup_errorno(self, 0, dh::error_code_t::kNotSupport);
  }

  // Generate classical ECDH component for hybrid KEMs (X25519 direct API or NIST curve via EVP_PKEY).
  if (kem_info.classical_public_size > 0) {
    if (NID_X25519 == kem_info.classical_ec_nid) {
      X25519_keypair(classical_pub_ptr, dh_context.boringssl_x25519_priv_);
      dh_context.boringssl_has_x25519_priv_ = true;
    } else {
      if (!kem_classical_ecdh_generate(kem_info.classical_ec_nid, kem_info.classical_public_size,
                                       dh_context.openssl_kem_pkey_, classical_pub_ptr)) {
        public_key.clear();
        clear_kem_context(dh_context);
        return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateKey);
      }
    }
  }

  dh_context.kem_self_public_key_ = public_key;
  return setup_errorno(self, 0, dh::error_code_t::kOk);
}

static dh::error_code_t kem_encapsulate_backend(dh &self, const kem_algorithm_info_t &kem_info,
                                                const unsigned char *peer_public_key, size_t peer_public_key_size,
                                                std::vector<unsigned char> &ciphertext,
                                                std::vector<unsigned char> &shared_secret) {
  COMPILER_UNUSED(peer_public_key_size);
  // Partition peer encapsulation key and output buffers per RFC 10024 component ordering.
  const unsigned char *peer_pq_pub =
      kem_info.classical_first ? (peer_public_key + kem_info.classical_public_size) : peer_public_key;
  const unsigned char *peer_classical_pub =
      kem_info.classical_first ? peer_public_key : (peer_public_key + kem_info.pq_public_size);

  ciphertext.resize(kem_info.ciphertext_size, 0);
  shared_secret.resize(kem_info.shared_secret_size, 0);
  unsigned char *pq_ct_ptr =
      kem_info.classical_first ? (ciphertext.data() + kem_info.classical_public_size) : ciphertext.data();
  unsigned char *classical_ct_ptr =
      kem_info.classical_first ? ciphertext.data() : (ciphertext.data() + kem_info.pq_ciphertext_size);
  unsigned char *pq_ss_ptr =
      kem_info.classical_first ? (shared_secret.data() + kem_info.classical_secret_size) : shared_secret.data();
  unsigned char *classical_ss_ptr =
      kem_info.classical_first ? shared_secret.data() : (shared_secret.data() + kem_info.pq_secret_size);

  // Parse and encapsulate against the ML-KEM component.
  CBS cbs;
  CBS_init(&cbs, peer_pq_pub, kem_info.pq_public_size);
  bool pq_encapped = false;
#      if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM768)
  if (ml_kem_param_set_t::kMlKem768 == kem_info.pq_param_set) {
    std::unique_ptr<struct MLKEM768_public_key> parsed_pub = gsl::make_unique<struct MLKEM768_public_key>();
    if (!parsed_pub) {
      ciphertext.clear();
      secure_clear_vector(shared_secret);
      return setup_errorno(self, 0, dh::error_code_t::kMalloc);
    }
    if (1 != MLKEM768_parse_public_key(parsed_pub.get(), &cbs)) {
      ciphertext.clear();
      secure_clear_vector(shared_secret);
      return setup_errorno(self, 0, dh::error_code_t::kInitDhReadKey);
    }
    MLKEM768_encap(pq_ct_ptr, pq_ss_ptr, parsed_pub.get());
    pq_encapped = true;
  }
#      endif
#      if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM1024)
  if (ml_kem_param_set_t::kMlKem1024 == kem_info.pq_param_set) {
    std::unique_ptr<struct MLKEM1024_public_key> parsed_pub = gsl::make_unique<struct MLKEM1024_public_key>();
    if (!parsed_pub) {
      ciphertext.clear();
      secure_clear_vector(shared_secret);
      return setup_errorno(self, 0, dh::error_code_t::kMalloc);
    }
    if (1 != MLKEM1024_parse_public_key(parsed_pub.get(), &cbs)) {
      ciphertext.clear();
      secure_clear_vector(shared_secret);
      return setup_errorno(self, 0, dh::error_code_t::kInitDhReadKey);
    }
    MLKEM1024_encap(pq_ct_ptr, pq_ss_ptr, parsed_pub.get());
    pq_encapped = true;
  }
#      endif
  if (!pq_encapped) {
    ciphertext.clear();
    secure_clear_vector(shared_secret);
    return setup_errorno(self, 0, dh::error_code_t::kNotSupport);
  }

  // Perform ephemeral classical ECDH for hybrid algorithms and cleanse ephemeral private material.
  if (kem_info.classical_public_size > 0) {
    if (NID_X25519 == kem_info.classical_ec_nid) {
      unsigned char ephemeral_priv[X25519_PRIVATE_KEY_LEN] = {};
      X25519_keypair(classical_ct_ptr, ephemeral_priv);
      int ok = X25519(classical_ss_ptr, ephemeral_priv, peer_classical_pub);
      OPENSSL_cleanse(ephemeral_priv, sizeof(ephemeral_priv));
      if (1 != ok) {
        ciphertext.clear();
        secure_clear_vector(shared_secret);
        return setup_errorno(self, 0, dh::error_code_t::kInitDhGenerateSecret);
      }
    } else {
      openssl_raii<EVP_PKEY> ephemeral_pkey{nullptr};
      if (!kem_classical_ecdh_generate(kem_info.classical_ec_nid, kem_info.classical_public_size, ephemeral_pkey.ref(),
                                       classical_ct_ptr) ||
          !kem_classical_ecdh_derive(kem_info.classical_ec_nid, ephemeral_pkey.get(), peer_classical_pub,
                                     kem_info.classical_public_size, kem_info.classical_secret_size,
                                     classical_ss_ptr)) {
        ciphertext.clear();
        secure_clear_vector(shared_secret);
        return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateSecret);
      }
    }
  }
  return setup_errorno(self, 0, dh::error_code_t::kOk);
}

static dh::error_code_t kem_decapsulate_backend(dh &self, const kem_algorithm_info_t &kem_info,
                                                dh::dh_context_t &dh_context, const unsigned char *ciphertext,
                                                size_t ciphertext_size, std::vector<unsigned char> &shared_secret) {
  COMPILER_UNUSED(ciphertext_size);
  // Partition peer ciphertext and shared-secret output buffers per RFC 10024 component ordering.
  const unsigned char *pq_ct = kem_info.classical_first ? (ciphertext + kem_info.classical_public_size) : ciphertext;
  const unsigned char *classical_ct =
      kem_info.classical_first ? ciphertext : (ciphertext + kem_info.pq_ciphertext_size);

  shared_secret.resize(kem_info.shared_secret_size, 0);
  unsigned char *pq_ss_ptr =
      kem_info.classical_first ? (shared_secret.data() + kem_info.classical_secret_size) : shared_secret.data();
  unsigned char *classical_ss_ptr =
      kem_info.classical_first ? shared_secret.data() : (shared_secret.data() + kem_info.pq_secret_size);

  // Decapsulate post-quantum ML-KEM ciphertext component.
  bool pq_decapped = false;
#      if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM768)
  if (ml_kem_param_set_t::kMlKem768 == kem_info.pq_param_set && dh_context.boringssl_mlkem768_priv_) {
    if (1 != MLKEM768_decap(pq_ss_ptr, pq_ct, kem_info.pq_ciphertext_size, dh_context.boringssl_mlkem768_priv_.get())) {
      secure_clear_vector(shared_secret);
      return setup_errorno(self, 0, dh::error_code_t::kInitDhGenerateSecret);
    }
    pq_decapped = true;
  }
#      endif
#      if defined(CRYPTO_DH_HAS_BORINGSSL_MLKEM1024)
  if (ml_kem_param_set_t::kMlKem1024 == kem_info.pq_param_set && dh_context.boringssl_mlkem1024_priv_) {
    if (1 !=
        MLKEM1024_decap(pq_ss_ptr, pq_ct, kem_info.pq_ciphertext_size, dh_context.boringssl_mlkem1024_priv_.get())) {
      secure_clear_vector(shared_secret);
      return setup_errorno(self, 0, dh::error_code_t::kInitDhGenerateSecret);
    }
    pq_decapped = true;
  }
#      endif
  if (!pq_decapped) {
    secure_clear_vector(shared_secret);
    return setup_errorno(self, 0, dh::error_code_t::kNotInited);
  }

  // Derive classical ECDH shared secret component for hybrid KEMs.
  if (kem_info.classical_public_size > 0) {
    if (NID_X25519 == kem_info.classical_ec_nid) {
      if (1 != X25519(classical_ss_ptr, dh_context.boringssl_x25519_priv_, classical_ct)) {
        secure_clear_vector(shared_secret);
        return setup_errorno(self, 0, dh::error_code_t::kInitDhGenerateSecret);
      }
    } else {
      if (!kem_classical_ecdh_derive(kem_info.classical_ec_nid, dh_context.openssl_kem_pkey_, classical_ct,
                                     kem_info.classical_public_size, kem_info.classical_secret_size,
                                     classical_ss_ptr)) {
        secure_clear_vector(shared_secret);
        return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateSecret);
      }
    }
  }
  return setup_errorno(self, 0, dh::error_code_t::kOk);
}

#    elif defined(CRYPTO_DH_HAS_LIBRESSL_MLKEM)
// LibreSSL 4.2+ <openssl/mlkem.h>: opaque rank-based ML-KEM API allocates output buffers inside libcrypto
// (caller must cleanse outputs and release via OPENSSL_free/CRYPTO_free) and pairs with EVP_PKEY ECDH.
static dh::error_code_t kem_generate_keypair_backend(dh &self, const kem_algorithm_info_t &kem_info,
                                                     dh::dh_context_t &dh_context,
                                                     std::vector<unsigned char> &public_key) {
  int rank = libressl_mlkem_rank(kem_info.pq_param_set);
  if (0 == rank) {
    return setup_errorno(self, 0, dh::error_code_t::kNotSupport);
  }

  std::unique_ptr<MLKEM_private_key, decltype(&MLKEM_private_key_free)> priv{MLKEM_private_key_new(rank),
                                                                             MLKEM_private_key_free};
  if (!priv) {
    return setup_errorno(self, 0, dh::error_code_t::kMalloc);
  }

  // Generate post-quantum keypair and copy heap-allocated raw encapsulation key into public_key.
  uint8_t *raw_pq_pub = nullptr;
  size_t raw_pq_pub_size = 0;
  int generated = MLKEM_generate_key(priv.get(), &raw_pq_pub, &raw_pq_pub_size, nullptr, nullptr);
  std::unique_ptr<uint8_t, decltype(&libressl_mlkem_free)> public_buffer{raw_pq_pub, libressl_mlkem_free};
  if (1 != generated || !public_buffer || raw_pq_pub_size != kem_info.pq_public_size) {
    return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateKey);
  }

  public_key.resize(kem_info.public_key_size, 0);
  unsigned char *pq_pub_ptr =
      kem_info.classical_first ? (public_key.data() + kem_info.classical_public_size) : public_key.data();
  unsigned char *classical_pub_ptr =
      kem_info.classical_first ? public_key.data() : (public_key.data() + kem_info.pq_public_size);
  memcpy(pq_pub_ptr, public_buffer.get(), raw_pq_pub_size);

  // Generate classical ECDH component for hybrid algorithms.
  openssl_raii<EVP_PKEY> classical_pkey{nullptr};
  if (kem_info.classical_public_size > 0) {
    if (!kem_classical_ecdh_generate(kem_info.classical_ec_nid, kem_info.classical_public_size, classical_pkey.ref(),
                                     classical_pub_ptr)) {
      public_key.clear();
      return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateKey);
    }
  }

  dh_context.kem_self_public_key_ = public_key;
  dh_context.libressl_kem_priv_ = priv.release();
  dh_context.openssl_kem_pkey_ = std::exchange(classical_pkey.ref(), nullptr);
  return setup_errorno(self, 0, dh::error_code_t::kOk);
}

static dh::error_code_t kem_encapsulate_backend(dh &self, const kem_algorithm_info_t &kem_info,
                                                const unsigned char *peer_public_key, size_t peer_public_key_size,
                                                std::vector<unsigned char> &ciphertext,
                                                std::vector<unsigned char> &shared_secret) {
  COMPILER_UNUSED(peer_public_key_size);
  int rank = libressl_mlkem_rank(kem_info.pq_param_set);
  if (0 == rank) {
    return setup_errorno(self, 0, dh::error_code_t::kNotSupport);
  }

  const unsigned char *peer_pq_pub =
      kem_info.classical_first ? (peer_public_key + kem_info.classical_public_size) : peer_public_key;
  const unsigned char *peer_classical_pub =
      kem_info.classical_first ? peer_public_key : (peer_public_key + kem_info.pq_public_size);

  // Parse peer ML-KEM public key and perform post-quantum encapsulation.
  MLKEM_public_key *parsed_pub = MLKEM_public_key_new(rank);
  if (nullptr == parsed_pub) {
    return setup_errorno(self, 0, dh::error_code_t::kMalloc);
  }
  if (1 != MLKEM_parse_public_key(parsed_pub, peer_pq_pub, kem_info.pq_public_size)) {
    MLKEM_public_key_free(parsed_pub);
    return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhReadKey);
  }

  uint8_t *raw_ct = nullptr;
  size_t raw_ct_size = 0;
  uint8_t *raw_ss = nullptr;
  size_t raw_ss_size = 0;
  int encap_ok = MLKEM_encap(parsed_pub, &raw_ct, &raw_ct_size, &raw_ss, &raw_ss_size);
  MLKEM_public_key_free(parsed_pub);
  auto release_ciphertext = gsl::finally([raw_ct, raw_ct_size] {
    if (nullptr != raw_ct) {
      OPENSSL_cleanse(raw_ct, raw_ct_size);
      libressl_mlkem_free(raw_ct);
    }
  });
  auto release_secret = gsl::finally([raw_ss, raw_ss_size] {
    if (nullptr != raw_ss) {
      OPENSSL_cleanse(raw_ss, raw_ss_size);
      libressl_mlkem_free(raw_ss);
    }
  });
  if (1 != encap_ok || nullptr == raw_ct || nullptr == raw_ss || raw_ct_size != kem_info.pq_ciphertext_size ||
      raw_ss_size != kem_info.pq_secret_size) {
    return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateSecret);
  }

  // Copy PQ outputs into the RFC 10024 slices.
  ciphertext.resize(kem_info.ciphertext_size, 0);
  shared_secret.resize(kem_info.shared_secret_size, 0);
  unsigned char *pq_ct_ptr =
      kem_info.classical_first ? (ciphertext.data() + kem_info.classical_public_size) : ciphertext.data();
  unsigned char *classical_ct_ptr =
      kem_info.classical_first ? ciphertext.data() : (ciphertext.data() + kem_info.pq_ciphertext_size);
  unsigned char *pq_ss_ptr =
      kem_info.classical_first ? (shared_secret.data() + kem_info.classical_secret_size) : shared_secret.data();
  unsigned char *classical_ss_ptr =
      kem_info.classical_first ? shared_secret.data() : (shared_secret.data() + kem_info.pq_secret_size);

  memcpy(pq_ct_ptr, raw_ct, raw_ct_size);
  memcpy(pq_ss_ptr, raw_ss, raw_ss_size);

  // Perform ephemeral classical ECDH for hybrid algorithms.
  if (kem_info.classical_public_size > 0) {
    openssl_raii<EVP_PKEY> ephemeral_pkey{nullptr};
    if (!kem_classical_ecdh_generate(kem_info.classical_ec_nid, kem_info.classical_public_size, ephemeral_pkey.ref(),
                                     classical_ct_ptr) ||
        !kem_classical_ecdh_derive(kem_info.classical_ec_nid, ephemeral_pkey.get(), peer_classical_pub,
                                   kem_info.classical_public_size, kem_info.classical_secret_size, classical_ss_ptr)) {
      ciphertext.clear();
      secure_clear_vector(shared_secret);
      return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateSecret);
    }
  }

  return setup_errorno(self, 0, dh::error_code_t::kOk);
}

static dh::error_code_t kem_decapsulate_backend(dh &self, const kem_algorithm_info_t &kem_info,
                                                dh::dh_context_t &dh_context, const unsigned char *ciphertext,
                                                size_t ciphertext_size, std::vector<unsigned char> &shared_secret) {
  COMPILER_UNUSED(ciphertext_size);
  const unsigned char *pq_ct = kem_info.classical_first ? (ciphertext + kem_info.classical_public_size) : ciphertext;
  const unsigned char *classical_ct =
      kem_info.classical_first ? ciphertext : (ciphertext + kem_info.pq_ciphertext_size);

  // Decapsulate post-quantum ML-KEM component and copy/cleanse heap-allocated shared secret.
  uint8_t *raw_ss = nullptr;
  size_t raw_ss_size = 0;
  int decap_ok = MLKEM_decap(dh_context.libressl_kem_priv_, pq_ct, kem_info.pq_ciphertext_size, &raw_ss, &raw_ss_size);
  auto release_secret = gsl::finally([raw_ss, raw_ss_size] {
    if (nullptr != raw_ss) {
      OPENSSL_cleanse(raw_ss, raw_ss_size);
      libressl_mlkem_free(raw_ss);
    }
  });
  if (1 != decap_ok || nullptr == raw_ss || raw_ss_size != kem_info.pq_secret_size) {
    return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateSecret);
  }

  shared_secret.resize(kem_info.shared_secret_size, 0);
  unsigned char *pq_ss_ptr =
      kem_info.classical_first ? (shared_secret.data() + kem_info.classical_secret_size) : shared_secret.data();
  unsigned char *classical_ss_ptr =
      kem_info.classical_first ? shared_secret.data() : (shared_secret.data() + kem_info.pq_secret_size);

  memcpy(pq_ss_ptr, raw_ss, raw_ss_size);

  // Derive classical ECDH shared secret component for hybrid algorithms.
  if (kem_info.classical_public_size > 0) {
    if (!kem_classical_ecdh_derive(kem_info.classical_ec_nid, dh_context.openssl_kem_pkey_, classical_ct,
                                   kem_info.classical_public_size, kem_info.classical_secret_size, classical_ss_ptr)) {
      secure_clear_vector(shared_secret);
      return setup_errorno(self, static_cast<int>(ERR_peek_error()), dh::error_code_t::kInitDhGenerateSecret);
    }
  }
  return setup_errorno(self, 0, dh::error_code_t::kOk);
}
#    endif

// Generate a fresh KEM keypair (clearing any previous state) and export its raw wire encapsulation key.
static dh::error_code_t kem_generate_keypair(dh &self, const kem_algorithm_info_t &kem_info,
                                             dh::dh_context_t &dh_context, std::vector<unsigned char> &public_key) {
  public_key.clear();
  clear_kem_context(dh_context);
  auto result = dh::error_code_t::kInitDhGenerateKey;
  auto discard_failed_keypair = gsl::finally([&] {
    if (dh::error_code_t::kOk != result) {
      public_key.clear();
      clear_kem_context(dh_context);
    }
  });
  result = kem_generate_keypair_backend(self, kem_info, dh_context, public_key);
  return result;
}

// Validate peer encapsulation key length and encapsulate ciphertext + shared secret using active backend.
static dh::error_code_t kem_encapsulate(dh &self, const kem_algorithm_info_t &kem_info,
                                        const unsigned char *peer_public_key, size_t peer_public_key_size,
                                        std::vector<unsigned char> &ciphertext,
                                        std::vector<unsigned char> &shared_secret) {
  ciphertext.clear();
  secure_clear_vector(shared_secret);
  if (nullptr == peer_public_key || 0 == peer_public_key_size) {
    return setup_errorno(self, 0, dh::error_code_t::kInvalidParam);
  }
  if (peer_public_key_size != kem_info.public_key_size) {
    return setup_errorno(self, 0, dh::error_code_t::kInitDhReadKey);
  }
  return kem_encapsulate_backend(self, kem_info, peer_public_key, peer_public_key_size, ciphertext, shared_secret);
}

// Validate private key presence and ciphertext length, then decapsulate shared secret using active backend.
static dh::error_code_t kem_decapsulate(dh &self, const kem_algorithm_info_t &kem_info, dh::dh_context_t &dh_context,
                                        const unsigned char *ciphertext, size_t ciphertext_size,
                                        std::vector<unsigned char> &shared_secret) {
  secure_clear_vector(shared_secret);
  if (nullptr == ciphertext || 0 == ciphertext_size) {
    return setup_errorno(self, 0, dh::error_code_t::kInvalidParam);
  }
  if (!kem_has_self_private_key(kem_info, dh_context)) {
    return setup_errorno(self, 0, dh::error_code_t::kNotInited);
  }
  if (ciphertext_size != kem_info.ciphertext_size) {
    return setup_errorno(self, 0, dh::error_code_t::kInitDhReadKey);
  }
  return kem_decapsulate_backend(self, kem_info, dh_context, ciphertext, ciphertext_size, shared_secret);
}
#  endif
}  // namespace
}  // namespace details

#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
dh::dh_context_t::~dh_context_t() { details::clear_kem_context(*this); }
#  endif

// =============== shared context ===============
ATFRAMEWORK_UTILS_API dh::shared_context::shared_context()
    : flags_(static_cast<uint32_t>(flags_t::kNone)),
      method_(method_t::kInvalid),
      dh_param_(gsl::make_unique<dh_param_t>()),
      random_engine_(gsl::make_unique<random_engine_t>()) {
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
  std::memset(static_cast<void *>(random_engine_.get()), 0, sizeof(random_engine_t));
#  endif
}

ATFRAMEWORK_UTILS_API dh::shared_context::shared_context(creator_helper &)
    : flags_(static_cast<uint32_t>(flags_t::kNone)),
      method_(method_t::kInvalid),
      dh_param_(gsl::make_unique<dh_param_t>()),
      random_engine_(gsl::make_unique<random_engine_t>()) {
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
  std::memset(static_cast<void *>(random_engine_.get()), 0, sizeof(random_engine_t));
#  endif
}

ATFRAMEWORK_UTILS_API dh::shared_context::~shared_context() { reset(); }

ATFRAMEWORK_UTILS_API dh::shared_context::ptr_t dh::shared_context::create() {
  creator_helper h;
  return std::make_shared<dh::shared_context>(h);
}

ATFRAMEWORK_UTILS_API dh::error_code_t dh::shared_context::init(nostd::string_view name) {
  if (name.empty()) {
    return error_code_t::kInvalidParam;
  }

  int ecp_idx = 1;
  const details::kem_algorithm_info_t *kem_info = nullptr;
  method_t method = method_t::kDh;
  if (name.size() > 5 && 0 == UTIL_STRFUNC_STRNCASE_CMP("ecdh:", name.data(), 5)) {
    method = method_t::kEcdh;

    while (nullptr != details::supported_dh_curves[ecp_idx][0]) {
      bool found = false;
      for (const auto &check_name : details::supported_dh_curves[ecp_idx]) {
        if (nullptr != check_name && strlen(check_name) + 5 == name.size() &&
            0 == UTIL_STRFUNC_STRNCASE_CMP(name.data() + 5, check_name, name.size() - 5)) {
          found = true;
          break;
        }
      }

      if (found) {
        break;
      }

      ++ecp_idx;
    }

    if (nullptr == details::supported_dh_curves[ecp_idx][0]) {
      return error_code_t::kNotSupport;
    }

// check if it's available
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
    if (0 == details::supported_dh_curves_openssl[ecp_idx]) {
      return error_code_t::kNotSupport;
    }
#  endif
  } else if (name.size() > 4 && 0 == UTIL_STRFUNC_STRNCASE_CMP("kem:", name.data(), 4)) {
    method = method_t::kKem;
    kem_info = details::find_kem_by_name(name.data() + 4, name.size() - 4);
    if (nullptr == kem_info || !details::is_kem_algorithm_supported(*kem_info)) {
      return error_code_t::kNotSupport;
    }
  }

  error_code_t ret = init(method);
  // init failed
  if (static_cast<int32_t>(ret) < 0) {
    return ret;
  }

  switch (method) {
#  if !defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
    case method_t::kDh: {
      // do nothing in client mode
      FILE *pem = nullptr;
      UTIL_FS_OPEN(pem_file_e, pem, std::string{name}.c_str(), "r");
      COMPILER_UNUSED(pem_file_e);
      if (nullptr == pem) {
        ret = error_code_t::kReadDhparamFile;
        break;
      }
      fseek(pem, 0, SEEK_END);
      size_t pem_sz = 0;
      {
        auto pem_sz_l = ftell(pem);
        if (pem_sz_l >= 0) {
          pem_sz = static_cast<size_t>(pem_sz_l);
        }
      }
      fseek(pem, 0, SEEK_SET);

// Read from pem file
#    if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL)
      do {
        dh_param_->param_buffer.resize(pem_sz);
        if (pem_sz > 0 && 0 == fread(dh_param_->param_buffer.data(), sizeof(unsigned char), pem_sz, pem)) {
          ret = error_code_t::kReadDhparamFile;
          break;
        }
        details::reset(dh_param_->param);
        dh_param_->param = BIO_new_mem_buf(dh_param_->param_buffer.data(), static_cast<int>(pem_sz));
        if (nullptr == dh_param_->param) {
          ret = error_code_t::kMalloc;
          break;
        }

        details::openssl_raii<EVP_PKEY> params_key{nullptr};

#      ifdef CRYPTO_USE_OPENSSL_WITH_OSSL_APIS
        // Just like codes in <openssl-3.0.0>/apps/dhparam.c
        // OSSL_DECODER_CTX_new_for_pkey writes a newly allocated EVP_PKEY* into *pkey on success,
        // so params_key must start as nullptr rather than pre-allocating with EVP_PKEY_new().
        details::openssl_raii<OSSL_DECODER_CTX> test_decoder_ctx{OSSL_DECODER_CTX_new_for_pkey(
            &params_key.ref(), nullptr, nullptr, "DH", OSSL_KEYMGMT_SELECT_DOMAIN_PARAMETERS, nullptr, nullptr)};
        if (!test_decoder_ctx) {
          ret = error_code_t::kReadDhparamFile;
          break;
        }
        if (!OSSL_DECODER_from_bio(test_decoder_ctx.get(), dh_param_->param) || nullptr == params_key.get()) {
          ret = error_code_t::kReadDhparamFile;
          break;
        }
#      else
        params_key.ref() = EVP_PKEY_new();
        if (nullptr == params_key.get()) {
          ret = error_code_t::kMalloc;
          break;
        }

        // check
        details::openssl_raii<DH> test_dh_ctx(PEM_read_bio_DHparams(dh_param_->param, nullptr, nullptr, nullptr));
        if (!test_dh_ctx) {
          ret = error_code_t::kReadDhparamFile;
          break;
        }

        // Maybe use EVP_PKEY_assign and DH_up_ref instead of EVP_PKEY_set1_DH, there is a BUG on openssl 1.1.1 and
        // fixed in 1.1.1f
        // @see https://github.com/openssl/openssl/issues/10592
        if (1 != EVP_PKEY_set1_DH(params_key.get(), test_dh_ctx.get())) {
          ret = error_code_t::kNotSupport;
          break;
        }
#      endif

        details::openssl_raii<EVP_PKEY_CTX> paramgen_ctx{
            details::initialize_pkey_ctx_by_pkey(params_key.get(), false, true)};
        if (nullptr == paramgen_ctx.get()) {
          ret = error_code_t::kNotSupport;
          break;
        }

#      if (defined(OPENSSL_API_COMPAT) && OPENSSL_API_COMPAT >= 0x10101000L) ||    \
          (defined(OPENSSL_API_LEVEL) && OPENSSL_API_LEVEL >= 10101) ||            \
          (!defined(LIBRESSL_VERSION_NUMBER) && defined(OPENSSL_VERSION_NUMBER) && \
           OPENSSL_VERSION_NUMBER >= 0x10101000L)
        if (1 != EVP_PKEY_param_check(paramgen_ctx.get())) {
          ret = error_code_t::kNotSupport;
          break;
        }
#      endif

        details::reset(dh_param_->keygen_ctx);
        dh_param_->keygen_ctx = details::initialize_pkey_ctx_by_pkey(params_key.get(), true, false);
        if (nullptr == dh_param_->keygen_ctx) {
          ret = error_code_t::kNotSupport;
          break;
        }
      } while (false);

      if (error_code_t::kOk != ret) {
        details::reset(dh_param_->param);
        dh_param_->param_buffer.clear();
      }

#    elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
      // mbedtls_dhm_read_params must has last character to be zero, so add one zero to the end
      dh_param_->param.resize(pem_sz * sizeof(unsigned char) + 1, 0);
      do {
        if (0 == fread(&dh_param_->param[0], sizeof(unsigned char), pem_sz, pem)) {
          ret = error_code_t::kReadDhparamFile;
          break;
        }

        // test
        mbedtls_dhm_context test_dh_ctx;
        mbedtls_dhm_init(&test_dh_ctx);
        if (0 != mbedtls_dhm_parse_dhm(&test_dh_ctx, reinterpret_cast<const unsigned char *>(dh_param_->param.data()),
                                       pem_sz + 1)) {
          ret = error_code_t::kInitDhparam;
        }
        mbedtls_dhm_free(&test_dh_ctx);

        if (error_code_t::kOk != ret) {
          dh_param_->param.clear();
        }
      } while (false);
#    endif

      UTIL_FS_CLOSE(pem);
      break;
    }
#  endif
    case method_t::kEcdh: {
// check if it's available
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
      // https://github.com/prithuadhikary/OPENSSL_EVP_ECDH_EXAMPLE/blob/master/main.c
      dh_param_->group_id = tls1_nid2group_id(details::supported_dh_curves_openssl[ecp_idx]);
      details::reset(dh_param_->keygen_ctx);
      dh_param_->keygen_ctx = details::initialize_ecdh_keygen_ctx_by_group_id(dh_param_->group_id);
      if (nullptr == dh_param_->keygen_ctx) {
        dh_param_->group_id = 0;
        ret = error_code_t::kNotSupport;
        break;
      }
#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
      const mbedtls_ecp_curve_info *curve = mbedtls_ecp_curve_info_from_name(details::supported_dh_curves[ecp_idx][0]);
      if (nullptr == curve) {
        ret = error_code_t::kNotSupport;
        break;
      }
      dh_param_->group_id = curve->grp_id;
#  endif
      break;
    }
    case method_t::kKem: {
      if (nullptr == kem_info) {
        ret = error_code_t::kNotSupport;
        break;
      }
      dh_param_->kem_id = static_cast<int32_t>(kem_info->id);
      break;
    }
    default: {
      ret = error_code_t::kNotSupport;
      break;
    }
  }

  if (static_cast<int32_t>(ret) < 0) {
    reset();
    return ret;
  }

  flags_ |= static_cast<uint32_t>(flags_t::kServerMode);
  flags_ &= ~static_cast<uint32_t>(flags_t::kClientMode);
  return ret;
}

ATFRAMEWORK_UTILS_API dh::error_code_t dh::shared_context::init(method_t method) {
  if (method_t::kInvalid != method_) {
    return error_code_t::kAlreadyInited;
  }

  if (method_t::kInvalid == method) {
    return error_code_t::kInvalidParam;
  }

  if (method_t::kKem == method) {
#  if !defined(CRYPTO_DH_HAS_KEM_BACKEND)
    return error_code_t::kNotSupport;
#  endif
  }

// random engine
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  if (method_t::kDh == method) {
    return error_code_t::kNotSupport;
  }
#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL)
#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
  mbedtls_ctr_drbg_init(&random_engine_->ctr_drbg);
  mbedtls_entropy_init(&random_engine_->entropy);

  int res =
      mbedtls_ctr_drbg_seed(&random_engine_->ctr_drbg, mbedtls_entropy_func, &random_engine_->entropy, nullptr, 0);
  if (0 != res) {
    mbedtls_ctr_drbg_free(&random_engine_->ctr_drbg);
    mbedtls_entropy_free(&random_engine_->entropy);
    // clear DH or ECDH data
    dh_param_->param.clear();
    return error_code_t::kInitRandomEngine;
  }
#  endif
  method_ = method;

  flags_ |= static_cast<uint32_t>(flags_t::kClientMode);
  return error_code_t::kOk;
}

ATFRAMEWORK_UTILS_API void dh::shared_context::reset() {
  flags_ = static_cast<uint32_t>(flags_t::kNone);
  if (method_t::kInvalid == method_) {
    return;
  }

  switch (method_) {
    case method_t::kDh:
    case method_t::kEcdh:
    case method_t::kKem: {
// clear pem file buffer
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
      // clear dh pem buffer
      if (nullptr != dh_param_->param) {
        details::reset(dh_param_->param);
        dh_param_->param_buffer.clear();
      }
      // clear ecp
      dh_param_->group_id = 0;
#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
      // clear dh pem buffer
      dh_param_->param.clear();
      // clear ecp
      dh_param_->group_id = MBEDTLS_ECP_DP_NONE;
#  endif
      dh_param_->kem_id = 0;
      break;
    }
    default: {
      // do nothing
      break;
    }
  }

  method_ = method_t::kInvalid;
// random engine
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  details::reset(dh_param_->param);
  details::reset(dh_param_->keygen_ctx);
#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
  mbedtls_ctr_drbg_free(&random_engine_->ctr_drbg);
  mbedtls_entropy_free(&random_engine_->entropy);
#  endif
}

ATFRAMEWORK_UTILS_API dh::error_code_t dh::shared_context::random(void *output, size_t output_sz) {
  if (method_t::kInvalid == method_) {
    return error_code_t::kNotInited;
  }

  if (nullptr == output || output_sz <= 0) {
    return error_code_t::kInvalidParam;
  }

  error_code_t ret = error_code_t::kOk;
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
#    if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  if (RAND_bytes(reinterpret_cast<unsigned char *>(output), output_sz) != 1) {
#    else
  if (output_sz > static_cast<size_t>(std::numeric_limits<int>::max()) ||
      RAND_bytes(reinterpret_cast<unsigned char *>(output), static_cast<int>(output_sz)) != 1) {
#    endif
    ret = error_code_t::kOperation;
  }

#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
  if (0 != mbedtls_ctr_drbg_random(&random_engine_->ctr_drbg, reinterpret_cast<unsigned char *>(output), output_sz)) {
    ret = error_code_t::kOperation;
  }
#  endif
  return ret;
}

ATFRAMEWORK_UTILS_API bool dh::shared_context::is_client_mode() const {
  return 0 != (flags_ & static_cast<uint32_t>(flags_t::kClientMode));
}

ATFRAMEWORK_UTILS_API dh::method_t dh::shared_context::get_method() const { return method_; }
ATFRAMEWORK_UTILS_API const dh::shared_context::dh_param_t &dh::shared_context::get_dh_parameter() const {
  return *dh_param_;
}
ATFRAMEWORK_UTILS_API const dh::shared_context::random_engine_t &dh::shared_context::get_random_engine() const {
  return *random_engine_;
}
ATFRAMEWORK_UTILS_API dh::shared_context::random_engine_t &dh::shared_context::get_random_engine() {
  return *random_engine_;
}

#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
ATFRAMEWORK_UTILS_API dh::error_code_t dh::shared_context::try_reset_ecp_id(int group_id) {
  if (0 != dh_param_->group_id && dh_param_->group_id != group_id) {
    return error_code_t::kAlgorithmMismatch;
  }

  dh_param_->group_id = group_id;
  details::reset(dh_param_->keygen_ctx);
  dh_param_->keygen_ctx = details::initialize_ecdh_keygen_ctx_by_group_id(dh_param_->group_id);
  if (nullptr == dh_param_->keygen_ctx) {
    dh_param_->group_id = 0;
    return error_code_t::kNotSupport;
  }

  return error_code_t::kOk;
}

#    if !defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
ATFRAMEWORK_UTILS_API dh::error_code_t dh::shared_context::try_reset_dh_params(BIGNUM *&DH_p, BIGNUM *&DH_g) {
  if (nullptr == DH_p || nullptr == DH_g) {
    return error_code_t::kInvalidParam;
  }
  error_code_t ret = error_code_t::kOk;
#      ifdef CRYPTO_USE_OPENSSL_WITH_OSSL_APIS
  details::openssl_raii<EVP_PKEY> params_key{nullptr};

  details::openssl_raii<OSSL_PARAM_BLD> ossl_param_bld{OSSL_PARAM_BLD_new()};
  if (ossl_param_bld.get() == nullptr || !OSSL_PARAM_BLD_push_BN(ossl_param_bld.get(), OSSL_PKEY_PARAM_FFC_P, DH_p) ||
      !OSSL_PARAM_BLD_push_BN(ossl_param_bld.get(), OSSL_PKEY_PARAM_FFC_G, DH_g)) {
    return error_code_t::kInitDhReadParam;
  }
  details::openssl_raii<OSSL_PARAM> ossl_params{OSSL_PARAM_BLD_to_param(ossl_param_bld.get())};
  if (ossl_params.get() == nullptr) {
    return error_code_t::kInitDhReadKey;
  }

  details::openssl_raii<EVP_PKEY_CTX> paramgen_ctx{EVP_PKEY_CTX_new_from_name(nullptr, "DH", nullptr)};
  if (nullptr == paramgen_ctx.get() || EVP_PKEY_fromdata_init(paramgen_ctx.get()) <= 0 ||
      EVP_PKEY_fromdata(paramgen_ctx.get(), &params_key.ref(), EVP_PKEY_KEYPAIR, ossl_params.get()) <= 0) {
    return error_code_t::kInitDhReadKey;
  }

  details::reset(dh_param_->keygen_ctx);
  dh_param_->keygen_ctx = details::initialize_pkey_ctx_by_pkey(params_key.get(), true, false);
  if (dh_param_->keygen_ctx == nullptr || EVP_PKEY_param_check_quick(dh_param_->keygen_ctx) != 1) {
    return error_code_t::kInitDhReadParam;
  }
#      else
  details::openssl_raii<EVP_PKEY> params_key{EVP_PKEY_new()};
  if (nullptr == params_key.get()) {
    return error_code_t::kMalloc;
  }

  DH *dh = DH_new();
  if (nullptr == dh) {
    return error_code_t::kMalloc;
  }
  if (!DH_set0_pqg(dh, DH_p, nullptr, DH_g)) {
    details::reset(dh);
    return error_code_t::kInitDhReadParam;
  }
  // Move into DH object after call DH_set0_pqg successfully.
  DH_p = nullptr;
  DH_g = nullptr;

  // Maybe use EVP_PKEY_assign and DH_up_ref instead of EVP_PKEY_set1_DH, there is a BUG on openssl 1.1.1 and fixed
  // in 1.1.1f
  // @see https://github.com/openssl/openssl/issues/10592
  if (1 != EVP_PKEY_set1_DH(params_key.get(), dh)) {
    details::reset(dh);
    return error_code_t::kOperation;
  }
  details::reset(dh);
  details::reset(dh_param_->keygen_ctx);
  dh_param_->keygen_ctx = details::initialize_pkey_ctx_by_pkey(params_key.get(), true, false);
  if (dh_param_->keygen_ctx == nullptr) {
    return error_code_t::kInitDhReadParam;
  }
#      endif
  return ret;
}
#    endif
#  endif

// --------------- shared context ---------------

ATFRAMEWORK_UTILS_API dh::dh() : last_errorno_(0), dh_context_(gsl::make_unique<dh_context_t>()) {
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
  std::memset(static_cast<void *>(dh_context_.get()), 0, sizeof(dh_context_t));
#  endif
}
ATFRAMEWORK_UTILS_API dh::~dh() { close(); }

ATFRAMEWORK_UTILS_API dh::error_code_t dh::init(shared_context::ptr_t shared_context_ptr) {
  if (shared_context_) {
    return details::setup_errorno(*this, 0, error_code_t::kAlreadyInited);
  }

  if (!shared_context_ptr) {
    return details::setup_errorno(*this, 0, error_code_t::kInvalidParam);
  }

  // shared_context_ptr must be initialized
  if (method_t::kInvalid == shared_context_ptr->get_method()) {
    return details::setup_errorno(*this, 0, error_code_t::kNotInited);
  }

  error_code_t ret = error_code_t::kOk;

  switch (shared_context_ptr->get_method()) {
#  if !defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
    case method_t::kDh: {
// init DH param file
#    if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL)
      if (false == shared_context_ptr->is_client_mode()) {
        if (nullptr == shared_context_ptr->get_dh_parameter().keygen_ctx) {
          ret = error_code_t::kNotServerMode;
          break;
        }
      }
#    elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
      // mbedtls_dhm_read_params
      do {
        mbedtls_dhm_init(&dh_context_->mbedtls_dh_ctx_);

        // client mode, just init , do not read PEM file
        if (false == shared_context_ptr->is_client_mode()) {
          int res = mbedtls_dhm_parse_dhm(
              &dh_context_->mbedtls_dh_ctx_,
              reinterpret_cast<const unsigned char *>(shared_context_ptr->get_dh_parameter().param.data()),
              shared_context_ptr->get_dh_parameter().param.size());
          if (0 != res) {
            ret = details::setup_errorno(*this, res, error_code_t::kInitDhparam);
            break;
          }
        }
      } while (false);

      if (error_code_t::kOk != ret) {
        mbedtls_dhm_free(&dh_context_->mbedtls_dh_ctx_);
      }
#    endif
      break;
    }
#  endif
    case method_t::kEcdh: {
// init DH param file
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
      if (false == shared_context_ptr->is_client_mode()) {
        if (nullptr == shared_context_ptr->get_dh_parameter().keygen_ctx) {
          ret = error_code_t::kNotServerMode;
          break;
        }
      }
#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
      // mbedtls_dhm_read_params
      do {
        mbedtls_ecdh_init(&dh_context_->mbedtls_ecdh_ctx_);

        if (false == shared_context_ptr->is_client_mode()) {
          int res =
              mbedtls_ecdh_setup(&dh_context_->mbedtls_ecdh_ctx_, shared_context_ptr->get_dh_parameter().group_id);
          if (0 != res) {
            ret = details::setup_errorno(*this, res, error_code_t::kInitDhparam);
            break;
          }
        }
      } while (false);

      if (error_code_t::kOk != ret) {
        mbedtls_ecdh_free(&dh_context_->mbedtls_ecdh_ctx_);
      }
#  endif
      break;
    }
    case method_t::kKem: {
#  if defined(CRYPTO_DH_HAS_KEM_BACKEND)
      if (false == shared_context_ptr->is_client_mode()) {
        if (nullptr == details::find_kem_by_id(shared_context_ptr->get_dh_parameter().kem_id)) {
          ret = error_code_t::kNotServerMode;
          break;
        }
      }
      dh_context_->kem_id_ = shared_context_ptr->get_dh_parameter().kem_id;
#  else
      ret = error_code_t::kNotSupport;
#  endif
      break;
    }
    default: {
      ret = details::setup_errorno(*this, 0, error_code_t::kNotSupport);
      break;
    }
  }

  if (error_code_t::kOk != ret) {
    return ret;
  }

  shared_context_ = std::move(shared_context_ptr);
  return details::setup_errorno(*this, 0, error_code_t::kOk);
}

ATFRAMEWORK_UTILS_API dh::error_code_t dh::close() {
  if (!shared_context_) {
    return details::setup_errorno(*this, 0, error_code_t::kNotInited);
  }

  shared_context::ptr_t shared_context_ptr;
  shared_context_ptr.swap(shared_context_);

#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  details::clear_kem_context(*dh_context_);
  dh_context_->kem_id_ = 0;
#  endif

  switch (shared_context_ptr->get_method()) {
    case method_t::kDh: {
// clear DH param file and cache
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
      details::reset(dh_context_->openssl_dh_peer_key_);
      details::reset(dh_context_->openssl_dh_pkey_);
#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
      mbedtls_dhm_free(&dh_context_->mbedtls_dh_ctx_);
#  endif
      break;
    }
    case method_t::kEcdh: {
// clear ecdh key and cache
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
      details::reset(dh_context_->openssl_ecdh_peer_key_);
      details::reset(dh_context_->openssl_ecdh_pkey_);
#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
      mbedtls_ecdh_free(&dh_context_->mbedtls_ecdh_ctx_);
#  endif
      break;
    }
    case method_t::kKem: {
      break;
    }
    default: {
      details::setup_errorno(*this, 0, error_code_t::kNotSupport);
      break;
    }
  }

#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  details::reset(dh_context_->openssl_pkey_ctx_);
#  endif

  return details::setup_errorno(*this, 0, error_code_t::kOk);
}

ATFRAMEWORK_UTILS_API void dh::set_last_errno(int e) { last_errorno_ = e; }

ATFRAMEWORK_UTILS_API int dh::get_last_errno() const { return last_errorno_; }

ATFRAMEWORK_UTILS_API dh::error_code_t dh::make_params(std::vector<unsigned char> &param) {
  if (!shared_context_) {
    return details::setup_errorno(*this, 0, error_code_t::kNotInited);
  }

  error_code_t ret = details::setup_errorno(*this, 0, error_code_t::kOk);
  switch (shared_context_->get_method()) {
#  if !defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
    case method_t::kDh: {
#    if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL)
      do {
        if (nullptr == shared_context_->get_dh_parameter().keygen_ctx) {
          ret = details::setup_errorno(*this, 0, error_code_t::kInitDhparam);
          break;
        }

        details::reset(dh_context_->openssl_dh_pkey_);
        if (EVP_PKEY_keygen(shared_context_->get_dh_parameter().keygen_ctx, &dh_context_->openssl_dh_pkey_) <= 0) {
          ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhparam);
        }

        if (nullptr == dh_context_->openssl_dh_pkey_) {
          ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhparam);
          break;
        }
      } while (false);

      if (error_code_t::kOk != ret) {
        details::reset(dh_context_->openssl_dh_pkey_);
        break;
      }

      if (nullptr == dh_context_->openssl_dh_pkey_) {
        ret = details::setup_errorno(*this, 0, error_code_t::kNotSupport);
        break;
      }

      // write big number into buffer, the size must be no less than BN_num_bytes()
      // @see https://www.openssl.org/docs/manmaster/crypto/BN_bn2bin.html
      // dump P,G,GX
      // @see int ssl3_send_server_key_exchange(SSL *s) in s3_srvr.c          -- openssl 1.0.x
      // @see int tls_construct_server_key_exchange(SSL *s) in statem_srvr.c  -- openssl 1.1.x/3.0.0
#      ifdef CRYPTO_USE_OPENSSL_WITH_OSSL_APIS
      BIGNUM *r[4] = {nullptr, nullptr, nullptr, nullptr};
      if (!EVP_PKEY_get_bn_param(dh_context_->openssl_dh_pkey_, OSSL_PKEY_PARAM_FFC_P, &r[0]) ||
          !EVP_PKEY_get_bn_param(dh_context_->openssl_dh_pkey_, OSSL_PKEY_PARAM_FFC_G, &r[1]) ||
          !EVP_PKEY_get_bn_param(dh_context_->openssl_dh_pkey_, OSSL_PKEY_PARAM_PUB_KEY, &r[2])) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateKey);
        for (auto &bn : r) {
          details::reset(bn);
        }
        break;
      }
#      else
      const BIGNUM *r[4] = {nullptr, nullptr, nullptr, nullptr};

      DH *dh_inst = EVP_PKEY_get0_DH(dh_context_->openssl_dh_pkey_);
      if (nullptr == dh_inst) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateKey);
        break;
      }

      const BIGNUM *self_pubkey = nullptr;
      DH_get0_key(dh_inst, &self_pubkey, nullptr);
      if (nullptr == self_pubkey) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateKey);
        break;
      }

      DH_get0_pqg(dh_inst, &r[0], nullptr, &r[1]);
      DH_get0_key(dh_inst, &r[2], nullptr);
#      endif
      // puts("make_params");
      // BN_print_fp(stdout, r[0]);
      // BN_print_fp(stdout, r[1]);
      // puts("r2");
      // BN_print_fp(stdout, r[2]);
      // puts("end");
      {
        size_t olen = 0;
        unsigned int nr[4] = {0};
        for (int i = 0; i < 4 && r[i] != nullptr; i++) {
          nr[i] = static_cast<unsigned int>(BN_num_bytes(r[i]));
          // DHM_MPI_EXPORT in mbedtls/polarssl use 2 byte to store length, so openssl/libressl/boringssl should use
          // OPENSSL_NO_SRP
          olen += static_cast<size_t>(nr[i] + 2);
        }

        param.resize(olen, 0);
        unsigned char *p = param.data();
        for (int i = 0; i < 4 && r[i] != nullptr; i++) {
          details::openssl_put_dh_point(r[i], p, olen);
        }
      }
#      ifdef CRYPTO_USE_OPENSSL_WITH_OSSL_APIS
      for (auto &bn : r) {
        details::reset(bn);
      }
#      endif

#    elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
      // size is P,G,GX
#      if MBEDTLS_VERSION_MAJOR >= 3
      size_t psz = mbedtls_dhm_get_len(&dh_context_->mbedtls_dh_ctx_);
      mbedtls_mpi ctx_G;
      mbedtls_mpi_init(&ctx_G);
      mbedtls_dhm_get_value(&dh_context_->mbedtls_dh_ctx_, MBEDTLS_DHM_PARAM_G, &ctx_G);
      size_t gsz = mbedtls_mpi_size(&ctx_G);
      mbedtls_mpi_free(&ctx_G);
#      else
      size_t psz = mbedtls_mpi_size(&dh_context_->mbedtls_dh_ctx_.P);
      size_t gsz = mbedtls_mpi_size(&dh_context_->mbedtls_dh_ctx_.G);
#      endif
      size_t olen = 0;
      // @see mbedtls_dhm_make_params, output P,G,GX. GX is smaller than P
      // each big number has 2 byte length
      param.resize(psz + psz + gsz + 6, 0);
      int res = mbedtls_dhm_make_params(&dh_context_->mbedtls_dh_ctx_, static_cast<int>(psz),
                                        reinterpret_cast<unsigned char *>(&param[0]), &olen, mbedtls_ctr_drbg_random,
                                        &shared_context_->get_random_engine().ctr_drbg);
      if (0 != res) {
        ret = details::setup_errorno(*this, res, error_code_t::kInitDhGenerateKey);
        break;
      }

      // resize if P,G,GX is small than param
      assert(olen <= psz + psz + gsz + 6);
      if (olen < param.size()) {
        param.resize(olen);
      }
#    endif
      break;
    }
#  endif
    case method_t::kEcdh: {
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
      do {
        if (nullptr == shared_context_->get_dh_parameter().keygen_ctx) {
          ret = details::setup_errorno(*this, 0, error_code_t::kInitDhparam);
          break;
        }

        details::reset(dh_context_->openssl_ecdh_pkey_);
        if (EVP_PKEY_keygen(shared_context_->get_dh_parameter().keygen_ctx, &dh_context_->openssl_ecdh_pkey_) <= 0) {
          ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhparam);
        }

        if (nullptr == dh_context_->openssl_ecdh_pkey_) {
          ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhparam);
          break;
        }
      } while (false);

      if (error_code_t::kOk != ret) {
        details::reset(dh_context_->openssl_ecdh_pkey_);
        break;
      }

      if (nullptr == dh_context_->openssl_ecdh_pkey_) {
        ret = details::setup_errorno(*this, 0, error_code_t::kNotSupport);
        break;
      }

      // pub key:
      //   EVP_PKEY_get1_tls_encodedpoint()
      //   EVP_PKEY_set1_tls_encodedpoint()
      // param:
      //   EVP_PKEY_id()
      //   pkey_set_type()
      //   EVP_PKEY_print_params()
      //   EVP_PKEY_print_params()
      int group_id = shared_context_->get_dh_parameter().group_id;
      unsigned char *point_data = nullptr;
      size_t encode_len =
          crypto_dh_EVP_PKEY_get1_tls_encodedpoint(group_id, dh_context_->openssl_ecdh_pkey_, &point_data);
      if (nullptr == point_data) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateKey);
        break;
      }
      // {
      //     int type_id = EVP_PKEY_id(dh_context_->openssl_ecdh_pkey_);
      //     if (EVP_PKEY_EC == type_id) {
      //         group_id = tls1_nid2group_id(...);
      //     } else {
      //         group_id = tls1_nid2group_id(type_id);
      //     }
      // }
      param.resize(encode_len + 4, 0);
      unsigned char *param_data = param.data();
      memcpy(param_data + 4, point_data, encode_len);
      OPENSSL_free(point_data);

      // Write data
      param_data[0] = NAMED_CURVE_TYPE;
      details::openssl_set_net_2(param_data + 1, static_cast<unsigned int>(group_id));
      param_data[3] = static_cast<unsigned char>(encode_len);

#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
      unsigned char buf[CRYPTO_DH_MAX_KEY_LEN];
      // size is ecp group(3byte) + point(unknown size)
      size_t olen = 0;
      // @see mbedtls_ecdh_make_params, output group and point
      int res = mbedtls_ecdh_make_params(&dh_context_->mbedtls_ecdh_ctx_, &olen, buf, sizeof(buf),
                                         mbedtls_ctr_drbg_random, &shared_context_->get_random_engine().ctr_drbg);
      if (0 != res) {
        ret = details::setup_errorno(*this, res, error_code_t::kInitDhGenerateKey);
        break;
      }
      param.assign(buf, buf + olen);
#  endif
      break;
    }
    case method_t::kKem: {
#  if defined(CRYPTO_DH_HAS_KEM_BACKEND)
      const details::kem_algorithm_info_t *kem_info = details::find_kem_by_id(dh_context_->kem_id_);
      if (nullptr == kem_info) {
        ret = details::setup_errorno(*this, 0, error_code_t::kInitDhparam);
        break;
      }

      std::vector<unsigned char> raw_public_key;
      ret = details::kem_generate_keypair(*this, *kem_info, *dh_context_, raw_public_key);
      if (error_code_t::kOk != ret) {
        break;
      }

      if (raw_public_key.size() > std::numeric_limits<uint16_t>::max()) {
        details::clear_kem_context(*dh_context_);
        ret = details::setup_errorno(*this, 0, error_code_t::kInitDhGenerateKey);
        break;
      }

      // Framed KEM ServerKeyExchange: [1B NAMED_CURVE_TYPE][2B TLS group id][2B key length][raw encapsulation key]
      param.resize(details::kKemServerKeyExchangeHeaderSize + raw_public_key.size(), 0);
      unsigned char *param_data = param.data();
      param_data[0] = NAMED_CURVE_TYPE;
      details::openssl_set_net_2(param_data + 1, kem_info->tls_group_id);
      details::openssl_set_net_2(param_data + 3, static_cast<unsigned int>(raw_public_key.size()));
      memcpy(param_data + details::kKemServerKeyExchangeHeaderSize, raw_public_key.data(), raw_public_key.size());
#  else
      ret = details::setup_errorno(*this, 0, error_code_t::kNotSupport);
#  endif
      break;
    }
    default: {
      ret = details::setup_errorno(*this, 0, error_code_t::kNotSupport);
      break;
    }
  }

  return ret;
}

ATFRAMEWORK_UTILS_API dh::error_code_t dh::read_params(const unsigned char *input, size_t ilen) {
  if (!shared_context_) {
    return details::setup_errorno(*this, 0, error_code_t::kNotInited);
  }

  if (nullptr == input || ilen == 0) {
    return details::setup_errorno(*this, 0, error_code_t::kInvalidParam);
  }

  error_code_t ret = details::setup_errorno(*this, 0, error_code_t::kOk);
  switch (shared_context_->get_method()) {
#  if !defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
    case method_t::kDh: {
#    if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL)
      // @see int ssl3_get_key_exchange(SSL *s) in s3_clnt.c                                          -- openssl 1.0.x
      // @see int tls_process_ske_dhe(SSL *s, PACKET *pkt, EVP_PKEY **pkey, int *al) in statem_clnt.c --
      // openssl 1.1.x/3.x.x
      details::openssl_raii<BIGNUM> DH_p{details::openssl_get_dh_point(input, ilen)};
      details::openssl_raii<BIGNUM> DH_g{details::openssl_get_dh_point(input, ilen)};
      details::openssl_raii<BIGNUM> DH_gy{details::openssl_get_dh_point(input, ilen)};
      if (nullptr == DH_p.get() || nullptr == DH_g.get()) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhReadParam);
        break;
      }
      if (nullptr == DH_gy.get()) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhReadKey);
        break;
      }
      ret = check_or_setup_dh_pg_gy(DH_p.ref(), DH_g.ref(), DH_gy.ref());
#    elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
      unsigned char *dh_params_beg = const_cast<unsigned char *>(input);
      int res = mbedtls_dhm_read_params(&dh_context_->mbedtls_dh_ctx_, &dh_params_beg, dh_params_beg + ilen);
      if (0 != res) {
        ret = details::setup_errorno(*this, res, error_code_t::kInitDhReadParam);
        break;
      }
#    endif
      break;
    }
#  endif
    case method_t::kEcdh: {
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
      /*
       * XXX: For now, we only support named (not generic) curves. In
       * this situation, the serverKeyExchange message has: [1 byte
       * CurveType], [2 byte CurveName] [1 byte length of encoded
       * point], followed by the actual encoded point itself
       */
      size_t curve_grp_len = 4;
      if (ilen < curve_grp_len) {
        ret = details::setup_errorno(*this, 0, error_code_t::kInitDhReadParam);
        break;
      }

      size_t encoded_pt_len = input[3];
      if (encoded_pt_len > ilen - curve_grp_len) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhReadParam);
        break;
      }

      int group_id = static_cast<int>(details::openssl_peek_net_2(input + 1));
      ret = check_or_setup_ecp_id(group_id);
      if (error_code_t::kOk != ret) {
        ret = details::setup_errorno(*this, 0, ret);
        break;
      }

      if (nullptr == shared_context_->get_dh_parameter().keygen_ctx) {
        ret = details::setup_errorno(*this, 0, error_code_t::kNotClientMode);
        break;
      }

      details::reset(dh_context_->openssl_ecdh_pkey_);
      if (EVP_PKEY_keygen(shared_context_->get_dh_parameter().keygen_ctx, &dh_context_->openssl_ecdh_pkey_) <= 0) {
        details::reset(dh_context_->openssl_ecdh_pkey_);
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateKey);
        break;
      }
      if (nullptr == dh_context_->openssl_ecdh_pkey_) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateKey);
        break;
      }

      details::reset(dh_context_->openssl_ecdh_peer_key_);
      dh_context_->openssl_ecdh_peer_key_ = details::initialize_peer_pkey_by_group_id(
          group_id, shared_context_->get_dh_parameter().keygen_ctx, &input[curve_grp_len], encoded_pt_len);
      if (nullptr == dh_context_->openssl_ecdh_peer_key_) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kNotSupport);
        break;
      }

#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
      const unsigned char *dh_params_beg = input;
      int res = mbedtls_ecdh_read_params(&dh_context_->mbedtls_ecdh_ctx_, &dh_params_beg, dh_params_beg + ilen);
      if (0 != res) {
        ret = details::setup_errorno(*this, res, error_code_t::kInitDhReadParam);
        break;
      }
#  endif
      break;
    }
    case method_t::kKem: {
#  if defined(CRYPTO_DH_HAS_KEM_BACKEND)
      if (ilen < details::kKemServerKeyExchangeHeaderSize || NAMED_CURVE_TYPE != input[0]) {
        ret = details::setup_errorno(*this, 0, error_code_t::kInitDhReadParam);
        break;
      }

      uint16_t group_id = static_cast<uint16_t>(details::openssl_peek_net_2(input + 1));
      size_t encoded_key_len = details::openssl_peek_net_2(input + 3);
      if (0 == encoded_key_len || encoded_key_len > ilen - details::kKemServerKeyExchangeHeaderSize) {
        ret = details::setup_errorno(*this, 0, error_code_t::kInitDhReadParam);
        break;
      }

      const details::kem_algorithm_info_t *kem_info = details::find_kem_by_tls_group_id(group_id);
      if (nullptr == kem_info || !details::is_kem_algorithm_supported(*kem_info)) {
        ret = details::setup_errorno(*this, 0, error_code_t::kNotSupport);
        break;
      }

      if (encoded_key_len != kem_info->public_key_size) {
        ret = details::setup_errorno(*this, 0, error_code_t::kInitDhReadParam);
        break;
      }

      int32_t current_kem_id = dh_context_->kem_id_;
      if (0 != current_kem_id && current_kem_id != static_cast<int32_t>(kem_info->id)) {
        ret = details::setup_errorno(*this, 0, error_code_t::kAlgorithmMismatch);
        break;
      }
      const unsigned char *peer_pub = &input[details::kKemServerKeyExchangeHeaderSize];
      if (!details::kem_validate_peer_public_key(*kem_info, peer_pub, encoded_key_len)) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhReadKey);
        break;
      }

      std::vector<unsigned char> public_key(peer_pub, peer_pub + encoded_key_len);
      details::clear_kem_context(*dh_context_);
      dh_context_->kem_peer_public_key_.swap(public_key);
      dh_context_->kem_id_ = static_cast<int32_t>(kem_info->id);
#  else
      ret = details::setup_errorno(*this, 0, error_code_t::kNotSupport);
#  endif
      break;
    }
    default: {
      ret = details::setup_errorno(*this, 0, error_code_t::kNotSupport);
      break;
    }
  }

  return ret;
}  // namespace crypto

ATFRAMEWORK_UTILS_API dh::error_code_t dh::make_public(std::vector<unsigned char> &param) {
  if (!shared_context_) {
    return details::setup_errorno(*this, 0, error_code_t::kNotInited);
  }

  error_code_t ret = details::setup_errorno(*this, 0, error_code_t::kOk);
  switch (shared_context_->get_method()) {
#  if !defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
    case method_t::kDh: {
#    if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL)
      if (nullptr == dh_context_->openssl_dh_pkey_) {
        ret = details::setup_errorno(*this, 0, error_code_t::kInitDhReadParam);
        break;
      }

#      ifdef CRYPTO_USE_OPENSSL_WITH_OSSL_APIS
      BIGNUM *self_pubkey = nullptr;
      if (!EVP_PKEY_get_bn_param(dh_context_->openssl_dh_pkey_, OSSL_PKEY_PARAM_PUB_KEY, &self_pubkey)) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateKey);
        details::reset(self_pubkey);
        break;
      }
#      else
      DH *dh_inst = EVP_PKEY_get0_DH(dh_context_->openssl_dh_pkey_);
      if (nullptr == dh_inst) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhReadParam);
        break;
      }

      int errcode = 0;
      const BIGNUM *self_pubkey = nullptr;
      DH_get0_key(dh_inst, &self_pubkey, nullptr);
      if (nullptr == self_pubkey) {
        ret = details::setup_errorno(*this, errcode, error_code_t::kInitDhGenerateKey);
        break;
      }
#      endif
      // write big number into buffer, the size must be no less than BN_num_bytes()
      // @see https://www.openssl.org/docs/manmaster/crypto/BN_bn2bin.html
      size_t dhparam_bnsz = static_cast<size_t>(BN_num_bytes(self_pubkey));
      param.resize(dhparam_bnsz, 0);
      BN_bn2bin(self_pubkey, param.data());
#      ifdef CRYPTO_USE_OPENSSL_WITH_OSSL_APIS
      details::reset(self_pubkey);
#      endif
#    elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
#      if MBEDTLS_VERSION_MAJOR >= 3
      size_t psz = mbedtls_dhm_get_len(&dh_context_->mbedtls_dh_ctx_);
#      else
      size_t psz = mbedtls_mpi_size(&dh_context_->mbedtls_dh_ctx_.P);
#      endif
      param.resize(psz, 0);
      int res = mbedtls_dhm_make_public(&dh_context_->mbedtls_dh_ctx_, static_cast<int>(psz), &param[0], psz,
                                        mbedtls_ctr_drbg_random, &shared_context_->get_random_engine().ctr_drbg);

      if (0 != res) {
        ret = details::setup_errorno(*this, res, error_code_t::kInitDhGenerateKey);
        break;
      }
#    endif
      break;
    }
#  endif
    case method_t::kEcdh: {
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
      if (nullptr == dh_context_->openssl_ecdh_pkey_) {
        ret = details::setup_errorno(*this, 0, error_code_t::kInitDhReadParam);
        break;
      }

      int group_id = shared_context_->get_dh_parameter().group_id;
      unsigned char *point_data = nullptr;
      size_t encode_len =
          crypto_dh_EVP_PKEY_get1_tls_encodedpoint(group_id, dh_context_->openssl_ecdh_pkey_, &point_data);
      if (nullptr == point_data) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateKey);
        break;
      }

      param.resize(encode_len + 1, 0);
      unsigned char *param_data = param.data();
      memcpy(param_data + 1, point_data, encode_len);
      OPENSSL_free(point_data);
      param_data[0] = static_cast<unsigned char>(encode_len);

#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
      unsigned char buf[CRYPTO_DH_MAX_KEY_LEN];
      // size is point(unknown size)
      size_t olen = 0;
      // @see mbedtls_ecdh_make_public, output group and point
      int res = mbedtls_ecdh_make_public(&dh_context_->mbedtls_ecdh_ctx_, &olen, buf, sizeof(buf),
                                         mbedtls_ctr_drbg_random, &shared_context_->get_random_engine().ctr_drbg);

      if (0 != res) {
        ret = details::setup_errorno(*this, res, error_code_t::kInitDhGenerateKey);
        break;
      }

      param.assign(buf, buf + olen);
#  endif
      break;
    }
    case method_t::kKem: {
#  if defined(CRYPTO_DH_HAS_KEM_BACKEND)
      const details::kem_algorithm_info_t *kem_info = details::find_kem_by_id(dh_context_->kem_id_);
      if (nullptr == kem_info) {
        ret = details::setup_errorno(*this, 0, error_code_t::kInitDhReadParam);
        break;
      }
      if (!dh_context_->kem_peer_public_key_.empty()) {
        std::vector<unsigned char> raw_ciphertext;
        std::vector<unsigned char> raw_secret;
        ret = details::kem_encapsulate(*this, *kem_info, dh_context_->kem_peer_public_key_.data(),
                                       dh_context_->kem_peer_public_key_.size(), raw_ciphertext, raw_secret);
        if (error_code_t::kOk != ret) {
          break;
        }
        details::secure_clear_vector(dh_context_->kem_shared_secret_);
        dh_context_->kem_shared_secret_.swap(raw_secret);
        param.swap(raw_ciphertext);
      } else if (!dh_context_->kem_self_public_key_.empty()) {
        param = dh_context_->kem_self_public_key_;
      } else {
        ret = details::setup_errorno(*this, 0, error_code_t::kInitDhReadParam);
      }
#  else
      ret = details::setup_errorno(*this, 0, error_code_t::kNotSupport);
#  endif
      break;
    }
    default: {
      ret = details::setup_errorno(*this, 0, error_code_t::kNotSupport);
      break;
    }
  }

  return ret;
}

ATFRAMEWORK_UTILS_API dh::error_code_t dh::read_public(const unsigned char *input, size_t ilen,
                                                       std::vector<unsigned char> *kem_ciphertext) {
  if (!shared_context_) {
    return details::setup_errorno(*this, 0, error_code_t::kNotInited);
  }

#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  if (method_t::kKem != shared_context_->get_method() && nullptr == shared_context_->get_dh_parameter().keygen_ctx) {
    return details::setup_errorno(*this, 0, error_code_t::kNotInited);
  }
#  endif

  if (nullptr == input || ilen == 0) {
    return details::setup_errorno(*this, 0, error_code_t::kInvalidParam);
  }

  error_code_t ret = details::setup_errorno(*this, 0, error_code_t::kOk);
  switch (shared_context_->get_method()) {
#  if !defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
    case method_t::kDh: {
#    if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL)
      if (nullptr == dh_context_->openssl_dh_pkey_) {
        ret = details::setup_errorno(*this, 0, error_code_t::kInitDhReadKey);
        break;
      }

      details::openssl_raii<BIGNUM> pub_key{BN_bin2bn(input, static_cast<int>(ilen), nullptr)};
      if (nullptr == pub_key.get()) {
        ret = details::setup_errorno(*this, 0, error_code_t::kInitDhReadKey);
        break;
      }

#      ifdef CRYPTO_USE_OPENSSL_WITH_OSSL_APIS
      details::openssl_raii<BIGNUM> DH_p{nullptr};
      details::openssl_raii<BIGNUM> DH_g{nullptr};
      if (!EVP_PKEY_get_bn_param(dh_context_->openssl_dh_pkey_, OSSL_PKEY_PARAM_FFC_P, &DH_p.ref()) ||
          !EVP_PKEY_get_bn_param(dh_context_->openssl_dh_pkey_, OSSL_PKEY_PARAM_FFC_G, &DH_g.ref())) {
        ret = details::setup_errorno(*this, 0, error_code_t::kInitDhReadParam);
        break;
      }
      if (nullptr == DH_p.get() || nullptr == DH_g.get()) {
        ret = details::setup_errorno(*this, 0, error_code_t::kInitDhReadParam);
        break;
      }

      details::openssl_raii<OSSL_PARAM_BLD> ossl_param_bld{OSSL_PARAM_BLD_new()};
      if (nullptr == ossl_param_bld.get() ||
          !OSSL_PARAM_BLD_push_BN(ossl_param_bld.get(), OSSL_PKEY_PARAM_FFC_P, DH_p.get()) ||
          !OSSL_PARAM_BLD_push_BN(ossl_param_bld.get(), OSSL_PKEY_PARAM_FFC_G, DH_g.get()) ||
          !OSSL_PARAM_BLD_push_BN(ossl_param_bld.get(), OSSL_PKEY_PARAM_PUB_KEY, pub_key.get())) {
        ret = error_code_t::kInitDhReadKey;
        break;
      }

      details::openssl_raii<OSSL_PARAM> ossl_params{OSSL_PARAM_BLD_to_param(ossl_param_bld.get())};
      if (ossl_params.get() == nullptr) {
        ret = error_code_t::kInitDhReadKey;
        break;
      }

      details::reset(dh_context_->openssl_dh_peer_key_);
      if (!EVP_PKEY_fromdata_init(shared_context_->get_dh_parameter().keygen_ctx) ||
          !EVP_PKEY_fromdata(shared_context_->get_dh_parameter().keygen_ctx, &dh_context_->openssl_dh_peer_key_,
                             EVP_PKEY_KEYPAIR, ossl_params.get())) {
        ret = error_code_t::kInitDhReadKey;
        break;
      }

      // @see test_fromdata_dh_named_group in <openssl-3.0.0>/test/evp_pkey_provided_test.c
      // printf("\nbefore pubkey: ");
      // BN_print_fp(stdout, pub_key.get());
      // if (!EVP_PKEY_set_bn_param(dh_context_->openssl_dh_peer_key_, OSSL_PKEY_PARAM_PUB_KEY, pub_key.get())) {
      //   ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateKey);
      //   break;
      // }
      // {
      //   BIGNUM *debug_bn = nullptr;
      //   EVP_PKEY_get_bn_param(dh_context_->openssl_dh_peer_key_, OSSL_PKEY_PARAM_PUB_KEY, &debug_bn);
      //   printf("\nbefore pubkey: ");
      //   BN_print_fp(stdout, debug_bn);
      //   BN_free(debug_bn);
      // }
#      else
      if (nullptr == dh_context_->openssl_dh_peer_key_) {
        EVP_PKEY_keygen(shared_context_->get_dh_parameter().keygen_ctx, &dh_context_->openssl_dh_peer_key_);
      }
      if (nullptr == dh_context_->openssl_dh_peer_key_) {
        ret = details::setup_errorno(*this, 0, error_code_t::kMalloc);
        break;
      }

      DH *dh_inst = EVP_PKEY_get0_DH(dh_context_->openssl_dh_peer_key_);
      if (nullptr == dh_inst) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateKey);
        break;
      }

      if (DH_set0_key(dh_inst, pub_key.get(), nullptr)) {
        pub_key.ref() = nullptr;
      }
#      endif

#    elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
      int res = mbedtls_dhm_read_public(&dh_context_->mbedtls_dh_ctx_, input, ilen);
      if (0 != res) {
        ret = details::setup_errorno(*this, res, error_code_t::kInitDhReadKey);
        break;
      }
#    endif
      break;
    }
#  endif
    case method_t::kEcdh: {
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
      if (nullptr == dh_context_->openssl_ecdh_pkey_) {
        ret = details::setup_errorno(*this, 0, error_code_t::kInitDhReadKey);
        break;
      }

      /* Get encoded point length */
      size_t point_len = input[0];
      if (point_len + 1 != ilen) {
        ret = details::setup_errorno(*this, 0, error_code_t::kInvalidParam);
        break;
      }

      details::reset(dh_context_->openssl_ecdh_peer_key_);
      dh_context_->openssl_ecdh_peer_key_ = details::initialize_peer_pkey_by_group_id(
          shared_context_->get_dh_parameter().group_id, shared_context_->get_dh_parameter().keygen_ctx, &input[1],
          point_len);
      if (nullptr == dh_context_->openssl_ecdh_peer_key_) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kNotSupport);
        break;
      }

#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
      int res = mbedtls_ecdh_read_public(&dh_context_->mbedtls_ecdh_ctx_, input, ilen);
      if (0 != res) {
        ret = details::setup_errorno(*this, res, error_code_t::kInitDhReadKey);
        break;
      }
#  endif
      break;
    }
    case method_t::kKem: {
#  if defined(CRYPTO_DH_HAS_KEM_BACKEND)
      const details::kem_algorithm_info_t *kem_info = details::find_kem_by_id(dh_context_->kem_id_);
      if (nullptr == kem_info) {
        ret = details::setup_errorno(*this, 0, error_code_t::kInitDhReadKey);
        break;
      }

      if (nullptr != kem_ciphertext) {
        std::vector<unsigned char> raw_ciphertext;
        std::vector<unsigned char> raw_secret;
        ret = details::kem_encapsulate(*this, *kem_info, input, ilen, raw_ciphertext, raw_secret);
        if (error_code_t::kOk != ret) {
          kem_ciphertext->clear();
          details::secure_clear_vector(dh_context_->kem_shared_secret_);
          break;
        }
        dh_context_->kem_peer_ciphertext_.clear();
        details::secure_clear_vector(dh_context_->kem_shared_secret_);
        dh_context_->kem_shared_secret_.swap(raw_secret);
        kem_ciphertext->swap(raw_ciphertext);
      } else {
        if (!details::kem_has_self_private_key(*kem_info, *dh_context_)) {
          ret = details::setup_errorno(*this, 0, error_code_t::kInitDhReadKey);
          break;
        }
        if (ilen != kem_info->ciphertext_size) {
          ret = details::setup_errorno(*this, 0, error_code_t::kInvalidParam);
          break;
        }
        details::secure_clear_vector(dh_context_->kem_shared_secret_);
        dh_context_->kem_peer_ciphertext_.assign(input, input + ilen);
      }
#  else
      COMPILER_UNUSED(kem_ciphertext);
      ret = details::setup_errorno(*this, 0, error_code_t::kNotSupport);
#  endif
      break;
    }
    default: {
      ret = details::setup_errorno(*this, 0, error_code_t::kNotSupport);
      break;
    }
  }

  return ret;
}

ATFRAMEWORK_UTILS_API dh::secret_buffer::secret_buffer(size_t size) : bytes_(size, 0) {}

ATFRAMEWORK_UTILS_API dh::secret_buffer::~secret_buffer() { details::secure_clear_vector(bytes_); }

ATFRAMEWORK_UTILS_API dh::secret_buffer::secret_buffer(secret_buffer &&other) noexcept { bytes_.swap(other.bytes_); }

ATFRAMEWORK_UTILS_API dh::secret_buffer &dh::secret_buffer::operator=(secret_buffer &&other) noexcept {
  if (this != &other) {
    details::secure_clear_vector(bytes_);
    bytes_.swap(other.bytes_);
  }
  return *this;
}

ATFRAMEWORK_UTILS_API dh::error_code_t dh::calc_secret(secret_buffer &output, const unsigned char *kem_ciphertext,
                                                       size_t kem_ciphertext_size) {
  return calc_secret(output.bytes_, kem_ciphertext, kem_ciphertext_size);
}

ATFRAMEWORK_UTILS_API dh::error_code_t dh::calc_secret(std::vector<unsigned char> &output,
                                                       const unsigned char *kem_ciphertext,
                                                       size_t kem_ciphertext_size) {
  bool completed = false;
  auto discard_failed_output = gsl::finally([&] {
    if (!completed) {
      details::secure_clear_vector(output);
    }
  });
  if (!shared_context_) {
    return details::setup_errorno(*this, 0, error_code_t::kNotInited);
  }

  if (method_t::kKem != shared_context_->get_method()) {
    details::secure_clear_vector(output);
  }
  error_code_t ret = details::setup_errorno(*this, 0, error_code_t::kOk);
  switch (shared_context_->get_method()) {
#  if !defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
    case method_t::kDh: {
#    if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL)
      if (nullptr == dh_context_->openssl_dh_pkey_) {
        ret = details::setup_errorno(*this, 0, error_code_t::kNotInited);
        break;
      }

      if (nullptr == dh_context_->openssl_dh_peer_key_) {
        ret = details::setup_errorno(*this, 0, error_code_t::kNotInited);
        break;
      }

      if (nullptr != dh_context_->openssl_pkey_ctx_) {
        if (dh_context_->openssl_dh_pkey_ != EVP_PKEY_CTX_get0_pkey(dh_context_->openssl_pkey_ctx_)) {
          details::reset(dh_context_->openssl_pkey_ctx_);
        }
      }

      if (nullptr == dh_context_->openssl_pkey_ctx_) {
        dh_context_->openssl_pkey_ctx_ = EVP_PKEY_CTX_new(dh_context_->openssl_dh_pkey_, nullptr);
        if (nullptr != dh_context_->openssl_pkey_ctx_) {
          if (EVP_PKEY_derive_init(dh_context_->openssl_pkey_ctx_) <= 0) {
            ret = details::setup_errorno(*this, static_cast<int>(ERR_get_error()), error_code_t::kInitDhGenerateSecret);
            details::reset(dh_context_->openssl_pkey_ctx_);
          }
        }
      }
      if (nullptr == dh_context_->openssl_pkey_ctx_) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_get_error()), error_code_t::kInitDhGenerateSecret);
        break;
      }

      if (dh_context_->openssl_dh_peer_key_ != EVP_PKEY_CTX_get0_peerkey(dh_context_->openssl_pkey_ctx_)) {
        if (EVP_PKEY_derive_set_peer(dh_context_->openssl_pkey_ctx_, dh_context_->openssl_dh_peer_key_) <= 0) {
          ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateSecret);
          break;
        }
      }

      // puts("pkey: params");
      // EVP_PKEY_print_params_fp(stdout, dh_context_->openssl_dh_pkey_, 2, nullptr);
      // puts("pkey: public");
      // EVP_PKEY_print_public_fp(stdout, dh_context_->openssl_dh_pkey_, 2, nullptr);
      // puts("pkey: private");
      // EVP_PKEY_print_private_fp(stdout, dh_context_->openssl_dh_pkey_, 2, nullptr);
      // puts("peer_key: params");
      // EVP_PKEY_print_params_fp(stdout, dh_context_->openssl_dh_peer_key_, 2, nullptr);
      // puts("peer_key: public");
      // EVP_PKEY_print_public_fp(stdout, dh_context_->openssl_dh_peer_key_, 2, nullptr);
      // puts("peer_key: private");
      // EVP_PKEY_print_private_fp(stdout, dh_context_->openssl_dh_peer_key_, 2, nullptr);

      size_t secret_len = 0;
      if (EVP_PKEY_derive(dh_context_->openssl_pkey_ctx_, nullptr, &secret_len) <= 0) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateSecret);
        break;
      }

      output.resize(((secret_len + 7) / 8) * 8, 0);
      if (EVP_PKEY_derive(dh_context_->openssl_pkey_ctx_, output.data(), &secret_len) <= 0) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateSecret);
        break;
      }
      output.resize(secret_len);

#    elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
      size_t psz = MBEDTLS_PREMASTER_SIZE;
      // generate next_secret
      output.resize(psz, 0);
      int res;
      res = mbedtls_dhm_calc_secret(&dh_context_->mbedtls_dh_ctx_, output.data(), psz, &psz, mbedtls_ctr_drbg_random,
                                    &shared_context_->get_random_engine().ctr_drbg);
      if (0 != res) {
        ret = details::setup_errorno(*this, res, error_code_t::kInitDhGenerateSecret);
        break;
      }
      output.resize(psz);

#    endif
      break;
    }
#  endif
    case method_t::kEcdh: {
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
      if (nullptr == dh_context_->openssl_ecdh_pkey_) {
        ret = details::setup_errorno(*this, 0, error_code_t::kNotInited);
        break;
      }

      if (nullptr == dh_context_->openssl_ecdh_peer_key_) {
        ret = details::setup_errorno(*this, 0, error_code_t::kNotInited);
        break;
      }

      if (nullptr != dh_context_->openssl_pkey_ctx_) {
        if (dh_context_->openssl_ecdh_pkey_ != EVP_PKEY_CTX_get0_pkey(dh_context_->openssl_pkey_ctx_)) {
          details::reset(dh_context_->openssl_pkey_ctx_);
        }
      }

      if (nullptr == dh_context_->openssl_pkey_ctx_) {
        dh_context_->openssl_pkey_ctx_ = EVP_PKEY_CTX_new(dh_context_->openssl_ecdh_pkey_, nullptr);
        if (nullptr != dh_context_->openssl_pkey_ctx_) {
          if (EVP_PKEY_derive_init(dh_context_->openssl_pkey_ctx_) <= 0) {
            ret = details::setup_errorno(*this, static_cast<int>(ERR_get_error()), error_code_t::kInitDhGenerateSecret);
            details::reset(dh_context_->openssl_pkey_ctx_);
          }
        }
      }

      if (nullptr == dh_context_->openssl_pkey_ctx_) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_get_error()), error_code_t::kInitDhGenerateSecret);
        break;
      }

#    if !defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
      if (dh_context_->openssl_ecdh_peer_key_ != EVP_PKEY_CTX_get0_peerkey(dh_context_->openssl_pkey_ctx_)) {
#    endif
        if (EVP_PKEY_derive_set_peer(dh_context_->openssl_pkey_ctx_, dh_context_->openssl_ecdh_peer_key_) <= 0) {
          ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateSecret);
          break;
        }
#    if !defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
      }
#    endif

      size_t secret_len = 0;
      if (EVP_PKEY_derive(dh_context_->openssl_pkey_ctx_, nullptr, &secret_len) <= 0) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateSecret);
        break;
      }

      output.resize(((secret_len + 7) / 8) * 8, 0);
      if (EVP_PKEY_derive(dh_context_->openssl_pkey_ctx_, output.data(), &secret_len) <= 0) {
        ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateSecret);
        break;
      }
      output.resize(secret_len);

#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
      unsigned char buf[CRYPTO_DH_MAX_KEY_LEN];
      // usually is group size
      size_t olen = 0;
      int res;
      res = mbedtls_ecdh_calc_secret(&dh_context_->mbedtls_ecdh_ctx_, &olen, buf, sizeof(buf), mbedtls_ctr_drbg_random,
                                     &shared_context_->get_random_engine().ctr_drbg);
      if (0 != res) {
        ret = details::setup_errorno(*this, res, error_code_t::kInitDhGenerateSecret);
        break;
      }

      output.assign(buf, buf + olen);
#  endif
      break;
    }
    case method_t::kKem: {
#  if defined(CRYPTO_DH_HAS_KEM_BACKEND)
      secret_buffer secret;
      const details::kem_algorithm_info_t *kem_info = details::find_kem_by_id(dh_context_->kem_id_);
      if (nullptr == kem_info) {
        ret = details::setup_errorno(*this, 0, error_code_t::kNotInited);
        break;
      }
      if (nullptr != kem_ciphertext || 0 != kem_ciphertext_size) {
        if (nullptr == kem_ciphertext || 0 == kem_ciphertext_size) {
          ret = details::setup_errorno(*this, 0, error_code_t::kInvalidParam);
          break;
        }
        ret = details::kem_decapsulate(*this, *kem_info, *dh_context_, kem_ciphertext, kem_ciphertext_size,
                                       secret.bytes_);
      } else if (!dh_context_->kem_shared_secret_.empty()) {
        secret.bytes_ = dh_context_->kem_shared_secret_;
      } else if (!dh_context_->kem_peer_ciphertext_.empty()) {
        ret = details::kem_decapsulate(*this, *kem_info, *dh_context_, dh_context_->kem_peer_ciphertext_.data(),
                                       dh_context_->kem_peer_ciphertext_.size(), secret.bytes_);
      } else {
        ret = details::setup_errorno(*this, 0, error_code_t::kNotInited);
      }
      if (error_code_t::kOk == ret) {
        // The ciphertext may be backed by the output buffer. Wipe it only after consuming it.
        details::secure_clear_vector(output);
        output.swap(secret.bytes_);
      }
#  else
      COMPILER_UNUSED(kem_ciphertext);
      COMPILER_UNUSED(kem_ciphertext_size);
      ret = details::setup_errorno(*this, 0, error_code_t::kNotSupport);
#  endif
      break;
    }
    default: {
      ret = details::setup_errorno(*this, 0, error_code_t::kNotSupport);
      break;
    }
  }

  completed = error_code_t::kOk == ret;
  return ret;
}

ATFRAMEWORK_UTILS_API const std::vector<std::string> &dh::get_all_curve_names() {
  static const auto supported_names = [] {
    std::vector<std::string> names;
    for (const auto &info : details::supported_kem_algorithms) {
      if (details::is_kem_algorithm_supported(info)) {
        names.push_back(std::string("kem:") + info.canonical_name);
      }
    }

    for (int i = 1; details::supported_dh_curves[i][0] != nullptr; ++i) {
      if (nullptr == details::supported_dh_curves[i][0] || 0 == strlen(details::supported_dh_curves[i][0])) {
        continue;
      }
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
      if (0 != details::supported_dh_curves_openssl[i]) {
        unsigned int gtype = 0;
        int group_id = tls1_nid2group_id(details::supported_dh_curves_openssl[i]);
        if (0 == group_id) {
          continue;
        }
        int nid = tls1_ec_group_id2nid(group_id, &gtype);
        if (0 == nid) {
          continue;
        }

        details::openssl_raii<EVP_PKEY_CTX> pctx_keygen{details::initialize_ecdh_keygen_ctx_by_group_id(group_id)};
        if (!pctx_keygen) {
          continue;
        }

        details::openssl_raii<EVP_PKEY> test_key{nullptr};
        if (EVP_PKEY_keygen(pctx_keygen.get(), &test_key.ref()) <= 0 || nullptr == test_key.get()) {
          continue;
        }

        unsigned char *point_data = nullptr;
        size_t encode_len = crypto_dh_EVP_PKEY_get1_tls_encodedpoint(group_id, test_key.get(), &point_data);
        // dh::make_params use param_data[3] = encode_len, which must be no more than UINT8_MAX
        if (nullptr == point_data || 0 == encode_len || encode_len > UINT8_MAX) {
          if (nullptr != point_data) {
            OPENSSL_free(point_data);
          }
          continue;
        }
        OPENSSL_free(point_data);

        for (const auto &curve_name : details::supported_dh_curves[i]) {
          if (nullptr != curve_name && 0 != curve_name[0]) {
            names.push_back(std::string("ecdh:") + curve_name);
            break;
          }
        }
      }
#  else
      const mbedtls_ecp_curve_info *curve_info = mbedtls_ecp_curve_info_from_name(details::supported_dh_curves[i][0]);
      if (nullptr != curve_info && 0 != mbedtls_ecdh_can_do(curve_info->grp_id)) {
        for (const auto &curve_name : details::supported_dh_curves[i]) {
          if (nullptr != curve_name && 0 != curve_name[0]) {
            names.push_back(std::string("ecdh:") + curve_name);
            break;
          }
        }
      }
#  endif
    }
    return names;
  }();
  return supported_names;
}

#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
dh::error_code_t dh::check_or_setup_ecp_id(int group_id) {
  if (!shared_context_) {
    return details::setup_errorno(*this, 0, error_code_t::kNotInited);
  }

  error_code_t ret = shared_context_->try_reset_ecp_id(group_id);
  if (error_code_t::kOk != ret) {
    return details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), ret);
  }

  if (nullptr == shared_context_->get_dh_parameter().keygen_ctx) {
    return details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateKey);
  }

  return ret;
}

#    if !defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
dh::error_code_t dh::check_or_setup_dh_pg_gy(BIGNUM *&DH_p, BIGNUM *&DH_g, BIGNUM *&DH_gy) {
  if (!shared_context_) {
    return details::setup_errorno(*this, 0, error_code_t::kNotInited);
  }

  if (nullptr != dh_context_->openssl_pkey_ctx_) {
    return error_code_t::kAlreadyInited;
  }

  // import P,G,GY
  // @see int ssl3_get_key_exchange(SSL *s) in s3_clnt.c                                          -- openssl 1.0.x
  // @see int tls_process_ske_dhe(SSL *s, PACKET *pkt, EVP_PKEY **pkey, int *al) in statem_clnt.c --
  // openssl 1.1.x/3.x.x

  // puts("check_or_setup_dh_pg_gy");
  // BN_print_fp(stdout, DH_p);
  // BN_print_fp(stdout, DH_g);
  // BN_print_fp(stdout, DH_gy);

  error_code_t ret = error_code_t::kOk;
  do {
    ret = shared_context_->try_reset_dh_params(DH_p, DH_g);
    if (error_code_t::kOk != ret) {
      break;
    }

    if (nullptr == shared_context_->get_dh_parameter().keygen_ctx) {
      ret = error_code_t::kInitDhGenerateKey;
      break;
    }

    details::reset(dh_context_->openssl_dh_pkey_);
    if (EVP_PKEY_keygen(shared_context_->get_dh_parameter().keygen_ctx, &dh_context_->openssl_dh_pkey_) <= 0) {
      details::reset(dh_context_->openssl_dh_pkey_);
      ret = details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), error_code_t::kInitDhGenerateKey);
      break;
    }

    do {
      // import GY(optional)
      if (nullptr == DH_gy) {
        break;
      }

#      ifdef CRYPTO_USE_OPENSSL_WITH_OSSL_APIS
      details::openssl_raii<OSSL_PARAM_BLD> ossl_param_bld{OSSL_PARAM_BLD_new()};
      if (nullptr == ossl_param_bld.get() ||
          !OSSL_PARAM_BLD_push_BN(ossl_param_bld.get(), OSSL_PKEY_PARAM_FFC_P, DH_p) ||
          !OSSL_PARAM_BLD_push_BN(ossl_param_bld.get(), OSSL_PKEY_PARAM_FFC_G, DH_g) ||
          !OSSL_PARAM_BLD_push_BN(ossl_param_bld.get(), OSSL_PKEY_PARAM_PUB_KEY, DH_gy)) {
        ret = error_code_t::kInitDhReadKey;
        break;
      }

      details::openssl_raii<OSSL_PARAM> ossl_params{OSSL_PARAM_BLD_to_param(ossl_param_bld.get())};
      if (ossl_params.get() == nullptr) {
        ret = error_code_t::kInitDhReadKey;
        break;
      }

      details::reset(dh_context_->openssl_dh_peer_key_);
      if (!EVP_PKEY_fromdata_init(shared_context_->get_dh_parameter().keygen_ctx) ||
          !EVP_PKEY_fromdata(shared_context_->get_dh_parameter().keygen_ctx, &dh_context_->openssl_dh_peer_key_,
                             EVP_PKEY_KEYPAIR, ossl_params.get())) {
        ret = error_code_t::kInitDhReadKey;
        break;
      }

      // if (!EVP_PKEY_set_bn_param(dh_context_->openssl_dh_peer_key_, OSSL_PKEY_PARAM_PUB_KEY, DH_gy)) {
      //   ret = error_code_t::kInitDhReadKey;
      //   break;
      // }

      // @see test_fromdata_dh_named_group in <openssl-3.0.0>/test/evp_pkey_provided_test.c
      // printf("\nbefore P: ");
      // BN_print_fp(stdout, DH_p);
      // printf("\nbefore G: ");
      // BN_print_fp(stdout, DH_g);
      // printf("\nbefore pubkey: ");
      // BN_print_fp(stdout, DH_gy);
      // {
      //   BIGNUM *debug_bn[3] = {nullptr, nullptr, nullptr};
      //   EVP_PKEY_get_bn_param(dh_context_->openssl_dh_peer_key_, OSSL_PKEY_PARAM_FFC_P, &debug_bn[0]);
      //   EVP_PKEY_get_bn_param(dh_context_->openssl_dh_peer_key_, OSSL_PKEY_PARAM_FFC_G, &debug_bn[1]);
      //   EVP_PKEY_get_bn_param(dh_context_->openssl_dh_peer_key_, OSSL_PKEY_PARAM_PUB_KEY, &debug_bn[2]);
      //   printf("\n after P: ");
      //   BN_print_fp(stdout, debug_bn[0]);
      //   printf("\n after G: ");
      //   BN_print_fp(stdout, debug_bn[1]);
      //   printf("\n after pubkey: ");
      //   BN_print_fp(stdout, debug_bn[2]);
      //   BN_free(debug_bn[0]);
      //   BN_free(debug_bn[1]);
      //   BN_free(debug_bn[2]);
      // }

#      else
      if (nullptr == dh_context_->openssl_dh_peer_key_) {
        EVP_PKEY_keygen(shared_context_->get_dh_parameter().keygen_ctx, &dh_context_->openssl_dh_peer_key_);
      }
      if (nullptr == dh_context_->openssl_dh_peer_key_) {
        ret = error_code_t::kInitDhGenerateKey;
        break;
      }

      DH *peer_dh = EVP_PKEY_get0_DH(dh_context_->openssl_dh_peer_key_);
      if (nullptr == peer_dh) {
        ret = error_code_t::kInitDhGenerateKey;
        break;
      }

      if (!DH_set0_key(peer_dh, DH_gy, nullptr)) {
        ret = error_code_t::kInitDhReadKey;
        break;
      }
      // Move out here
      DH_gy = nullptr;
#      endif
    } while (false);
  } while (false);
  return details::setup_errorno(*this, static_cast<int>(ERR_peek_error()), ret);
}
#    endif
#  endif

}  // namespace crypto
ATFRAMEWORK_UTILS_NAMESPACE_END
#endif

// NOLINTEND(misc-include-cleaner,readability-use-concise-preprocessor-directives)
