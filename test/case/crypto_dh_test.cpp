// Copyright 2026 atframework

#ifndef OPENSSL_SUPPRESS_DEPRECATED
#define OPENSSL_SUPPRESS_DEPRECATED
#endif
#include "algorithm/crypto_dh.h"
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "algorithm/crypto_cipher.h"
#include "common/file_system.h"
#include "frame/test_macros.h"

#ifdef CRYPTO_DH_ENABLED

#if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL)
#  include <openssl/rand.h>
#  if !defined(OPENSSL_NO_DEPRECATED_3_0)
namespace {
static int random_result;
static int fail_random(unsigned char *, int) { return random_result; }
}  // namespace

CASE_TEST(crypto_dh, random_propagates_backend_failure) {
  auto context = atfw::util::crypto::dh::shared_context::create();
  unsigned char output[16] = {};
  CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kNotInited, context->random(output, sizeof(output)));
  auto result = context->init("ecdh:X25519");
  CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, result);
  if (result != 0) {
    return;
  }
  const RAND_METHOD *previous = RAND_get_rand_method();
  RAND_METHOD failing = {};
  failing.bytes = fail_random;
  const int installed = RAND_set_rand_method(&failing);
  CASE_EXPECT_EQ(1, installed);
  if (installed == 1) {
    for (int value : {0, -1}) {
      random_result = value;
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOperation, context->random(output, sizeof(output)));
    }
    CASE_EXPECT_EQ(1, RAND_set_rand_method(previous));
  }
}
#  endif
#endif

#if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
    defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
struct openssl_test_init_wrapper_for_dh {
  openssl_test_init_wrapper_for_dh() { atfw::util::crypto::cipher::init_global_algorithm(); }

  ~openssl_test_init_wrapper_for_dh() { atfw::util::crypto::cipher::cleanup_global_algorithm(); }
};

static std::shared_ptr<openssl_test_init_wrapper_for_dh> openssl_test_inited_for_dh;

#endif

CASE_TEST(crypto_dh, get_all_curve_names) {
#if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
    defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  if (!openssl_test_inited_for_dh) {
    openssl_test_inited_for_dh = std::make_shared<openssl_test_init_wrapper_for_dh>();
  }
#endif
  const std::vector<std::string> &all_curves = atfw::util::crypto::dh::get_all_curve_names();
  std::stringstream ss;
  for (size_t i = 0; i < all_curves.size(); ++i) {
    if (i) {
      ss << ",";
    }

    ss << all_curves[i];
  }

  CASE_MSG_INFO() << "All curves: " << ss.str() << std::endl;
#if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
    defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  // Openssl 1.0.1 or lower do not support ECDH
#  if (defined(OPENSSL_API_COMPAT) && OPENSSL_API_COMPAT >= 0x10002000L) || \
      (defined(OPENSSL_API_LEVEL) && OPENSSL_API_LEVEL >= 10002) ||         \
      (!defined(LIBRESSL_VERSION_NUMBER) && defined(OPENSSL_VERSION_NUMBER) && OPENSSL_VERSION_NUMBER >= 0x10002000L)
  CASE_EXPECT_NE(0, all_curves.size());
#  endif
#endif
}

// Expected per-curve availability for the active backend, used as adaptation
// regression checks. Exactly one crypto backend is active inside CRYPTO_DH_ENABLED.
//   * Traditional OpenSSL/LibreSSL/BoringSSL EC curves are expected when their NID is defined.
//   * X25519/X448 need backend-specific EVP keygen support; an object NID alone is not enough.
//   * mbedtls exposes a curve iff the MBEDTLS_ECP_DP_*_ENABLED config is set.
// LibreSSL 3.7.0+ exposes X25519 via EVP/raw key APIs, but does not expose an X448 EVP method.
// X448 is forced to 0 on BoringSSL/LibreSSL/mbedtls because current keygen/ECDH support is absent there.
// Only the universally available curves are hard-asserted; provider/config dependent curves are exercised when
// reported.
#if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
#  ifdef MBEDTLS_ECP_DP_CURVE25519_ENABLED
#    define CRYPTO_DH_TEST_EXPECT_X25519 1
#  else
#    define CRYPTO_DH_TEST_EXPECT_X25519 0
#  endif
#  define CRYPTO_DH_TEST_EXPECT_X448 0
#  ifdef MBEDTLS_ECP_DP_SECP224R1_ENABLED
#    define CRYPTO_DH_TEST_EXPECT_SECP224R1 1
#  else
#    define CRYPTO_DH_TEST_EXPECT_SECP224R1 0
#  endif
#  ifdef MBEDTLS_ECP_DP_SECP256R1_ENABLED
#    define CRYPTO_DH_TEST_EXPECT_SECP256R1 1
#  else
#    define CRYPTO_DH_TEST_EXPECT_SECP256R1 0
#  endif
#  ifdef MBEDTLS_ECP_DP_SECP384R1_ENABLED
#    define CRYPTO_DH_TEST_EXPECT_SECP384R1 1
#  else
#    define CRYPTO_DH_TEST_EXPECT_SECP384R1 0
#  endif
#  ifdef MBEDTLS_ECP_DP_SECP521R1_ENABLED
#    define CRYPTO_DH_TEST_EXPECT_SECP521R1 1
#  else
#    define CRYPTO_DH_TEST_EXPECT_SECP521R1 0
#  endif
#elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
    defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL)
#    ifdef NID_X25519
#      define CRYPTO_DH_TEST_EXPECT_X25519 1
#    else
#      define CRYPTO_DH_TEST_EXPECT_X25519 0
#    endif
#    ifdef NID_X448
#      define CRYPTO_DH_TEST_EXPECT_X448 1
#    else
#      define CRYPTO_DH_TEST_EXPECT_X448 0
#    endif
#  elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
#    ifdef NID_X25519
#      define CRYPTO_DH_TEST_EXPECT_X25519 1
#    else
#      define CRYPTO_DH_TEST_EXPECT_X25519 0
#    endif
#    define CRYPTO_DH_TEST_EXPECT_X448 0
#  else
#    if defined(NID_X25519) && defined(LIBRESSL_VERSION_NUMBER) && LIBRESSL_VERSION_NUMBER >= 0x3070000fL
#      define CRYPTO_DH_TEST_EXPECT_X25519 1
#    else
#      define CRYPTO_DH_TEST_EXPECT_X25519 0
#    endif
#    define CRYPTO_DH_TEST_EXPECT_X448 0
#  endif
#  ifdef NID_secp224r1
#    define CRYPTO_DH_TEST_EXPECT_SECP224R1 1
#  else
#    define CRYPTO_DH_TEST_EXPECT_SECP224R1 0
#  endif
#  ifdef NID_X9_62_prime256v1
#    define CRYPTO_DH_TEST_EXPECT_SECP256R1 1
#  else
#    define CRYPTO_DH_TEST_EXPECT_SECP256R1 0
#  endif
#  ifdef NID_secp384r1
#    define CRYPTO_DH_TEST_EXPECT_SECP384R1 1
#  else
#    define CRYPTO_DH_TEST_EXPECT_SECP384R1 0
#  endif
#  ifdef NID_secp521r1
#    define CRYPTO_DH_TEST_EXPECT_SECP521R1 1
#  else
#    define CRYPTO_DH_TEST_EXPECT_SECP521R1 0
#  endif
#else
#  define CRYPTO_DH_TEST_EXPECT_X25519 0
#  define CRYPTO_DH_TEST_EXPECT_X448 0
#  define CRYPTO_DH_TEST_EXPECT_SECP224R1 0
#  define CRYPTO_DH_TEST_EXPECT_SECP256R1 0
#  define CRYPTO_DH_TEST_EXPECT_SECP384R1 0
#  define CRYPTO_DH_TEST_EXPECT_SECP521R1 0
#endif

namespace {
// Case-insensitive check for whether a curve (e.g. "x25519", "p-256") is reported by
// get_all_curve_names(). Names are stored as "ecdh:<name>" with the canonical casing of
// the supported_dh_curves table, so the suffix comparison ignores case.
static bool crypto_dh_test_has_curve(const char *name) {
  const std::vector<std::string> &all_curves = atfw::util::crypto::dh::get_all_curve_names();
  size_t name_len = strlen(name);
  for (const std::string &curve_name : all_curves) {
    if (curve_name.size() != name_len + 5 || curve_name.compare(0, 5, "ecdh:") != 0) {
      continue;
    }

    bool match = true;
    for (size_t i = 0; i < name_len; ++i) {
      char lhs = curve_name[5 + i];
      char rhs = name[i];
      if (lhs >= 'A' && lhs <= 'Z') {
        lhs = static_cast<char>(lhs - 'A' + 'a');
      }
      if (rhs >= 'A' && rhs <= 'Z') {
        rhs = static_cast<char>(rhs - 'A' + 'a');
      }
      if (lhs != rhs) {
        match = false;
        break;
      }
    }
    if (match) {
      return true;
    }
  }
  return false;
}

// Runs a full client/server ECDH key exchange for the given curve name (e.g. "x25519").
// Returns the shared secret size in bytes on success, or 0 on any failure.
static size_t crypto_dh_test_exchange(const char *curve_name) {
  std::string ecdh_name = std::string("ecdh:") + curve_name;
  atfw::util::crypto::dh cli_dh;
  atfw::util::crypto::dh svr_dh;

  {
    atfw::util::crypto::dh::shared_context::ptr_t svr_shctx = atfw::util::crypto::dh::shared_context::create();
    if (atfw::util::crypto::dh::error_code_t::kOk != svr_shctx->init(ecdh_name.c_str()) ||
        atfw::util::crypto::dh::error_code_t::kOk != svr_dh.init(svr_shctx)) {
      return 0;
    }
  }
  {
    atfw::util::crypto::dh::shared_context::ptr_t cli_shctx = atfw::util::crypto::dh::shared_context::create();
    if (atfw::util::crypto::dh::error_code_t::kOk != cli_shctx->init(atfw::util::crypto::dh::method_t::kEcdh) ||
        atfw::util::crypto::dh::error_code_t::kOk != cli_dh.init(cli_shctx)) {
      return 0;
    }
  }

  std::vector<unsigned char> switch_params;
  std::vector<unsigned char> switch_public;
  std::vector<unsigned char> cli_secret;
  std::vector<unsigned char> svr_secret;

  if (atfw::util::crypto::dh::error_code_t::kOk != svr_dh.make_params(switch_params) ||
      atfw::util::crypto::dh::error_code_t::kOk != cli_dh.read_params(switch_params.data(), switch_params.size()) ||
      atfw::util::crypto::dh::error_code_t::kOk != cli_dh.make_public(switch_public) ||
      atfw::util::crypto::dh::error_code_t::kOk != cli_dh.calc_secret(cli_secret) ||
      atfw::util::crypto::dh::error_code_t::kOk != svr_dh.read_public(switch_public.data(), switch_public.size()) ||
      atfw::util::crypto::dh::error_code_t::kOk != svr_dh.calc_secret(svr_secret)) {
    return 0;
  }

  if (cli_secret.empty() || cli_secret.size() != svr_secret.size() ||
      0 != memcmp(cli_secret.data(), svr_secret.data(), svr_secret.size())) {
    return 0;
  }
  return svr_secret.size();
}
}  // namespace

// Checks that the crypto backend (OpenSSL/LibreSSL/BoringSSL/mbedtls) and its version
// correctly adapt every supported key agreement algorithm. For each algorithm it verifies
// runtime availability reported by get_all_curve_names() and runs a full key exchange.
// Universally available curves are hard-asserted; provider/config dependent curves
// (secp256k1, brainpool, ...) are exercised only when the backend reports them.
CASE_TEST(crypto_dh, ecdh_algorithm_adaptation) {
#if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
    defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  if (!openssl_test_inited_for_dh) {
    openssl_test_inited_for_dh = std::make_shared<openssl_test_init_wrapper_for_dh>();
  }
#endif

  struct curve_case {
    const char *name;
    bool expected;
  };
  const curve_case cases[] = {
      {"x25519", CRYPTO_DH_TEST_EXPECT_X25519 != 0},
      {"x448", CRYPTO_DH_TEST_EXPECT_X448 != 0},
      {"secp224r1", CRYPTO_DH_TEST_EXPECT_SECP224R1 != 0},
      {"secp256r1", CRYPTO_DH_TEST_EXPECT_SECP256R1 != 0},
      {"secp384r1", CRYPTO_DH_TEST_EXPECT_SECP384R1 != 0},
      {"secp521r1", CRYPTO_DH_TEST_EXPECT_SECP521R1 != 0},
      {"secp192r1", false},
      {"secp256k1", false},
      {"secp224k1", false},
      {"secp192k1", false},
      {"brainpoolP256r1", false},
      {"brainpoolP384r1", false},
      {"brainpoolP512r1", false},
  };

  size_t available_count = 0;
  size_t exchange_ok = 0;
  for (const curve_case &c : cases) {
    bool available = crypto_dh_test_has_curve(c.name);
    CASE_MSG_INFO() << "Algorithm ecdh:" << c.name << " => expected=" << (c.expected ? "yes" : "no")
                    << ", available=" << (available ? "yes" : "no") << std::endl;
    if (c.expected) {
      // Adaptation regression check: a curve the backend supports must be exposed.
      CASE_EXPECT_TRUE(available);
    }
    if (!available) {
      continue;
    }
    ++available_count;
    size_t secret_bytes = crypto_dh_test_exchange(c.name);
    CASE_MSG_INFO() << "  Exchange ecdh:" << c.name << " => secret " << (secret_bytes * 8) << " bits" << std::endl;
    CASE_EXPECT_GT(secret_bytes, 0);
    if (secret_bytes > 0) {
      ++exchange_ok;
    }
  }

  CASE_MSG_INFO() << "ECDH adaptation: " << available_count << " curves available, " << exchange_ok
                  << " key exchanges passed." << std::endl;
  CASE_EXPECT_GT(exchange_ok, 0);
}

#if !defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
CASE_TEST(crypto_dh, dh) {
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL)
  if (!openssl_test_inited_for_dh) {
    openssl_test_inited_for_dh = std::make_shared<openssl_test_init_wrapper_for_dh>();
  }
#  endif

  int test_times = 32;
  int left_times = test_times;
  size_t key_bits = 0;
  // 单元测试多次以定位openssl是否内存泄漏的问题
  // 单元测试发现openssl内部有11处still
  // reachable内存大约72KB。并且不随测试次数增加而增加。初步判断为openssl内部分配的全局数据未释放

  while (left_times-- > 0) {
    // client shared context & dh
    atfw::util::crypto::dh cli_dh;

    // server shared context & dh
    atfw::util::crypto::dh svr_dh;

    // server - init: read and setup server dh params
    {
      atfw::util::crypto::dh::shared_context::ptr_t svr_shctx = atfw::util::crypto::dh::shared_context::create();

      std::string dir;
      CASE_EXPECT_TRUE(atfw::util::file_system::dirname(__FILE__, 0, dir, 2));
      dir += atfw::util::file_system::DIRECTORY_SEPARATOR;
      dir += "resource";
      dir += atfw::util::file_system::DIRECTORY_SEPARATOR;
      dir += "test-dhparam.pem";
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_shctx->init(dir.c_str()));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh.init(svr_shctx));
    }

    // client - init: read and setup client shared context
    {
      atfw::util::crypto::dh::shared_context::ptr_t cli_shctx = atfw::util::crypto::dh::shared_context::create();
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, cli_shctx->init(atfw::util::crypto::dh::method_t::kDh));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, cli_dh.init(cli_shctx));
    }

    std::vector<unsigned char> switch_params;
    std::vector<unsigned char> switch_public;
    std::vector<unsigned char> cli_secret;
    std::vector<unsigned char> svr_secret;

    // step 1 - server: make private key and public key
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh.make_params(switch_params));

    // step 2 - client: read dhparam and public key of server
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                   cli_dh.read_params(switch_params.data(), switch_params.size()));

    // step 3 - client: make public key
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, cli_dh.make_public(switch_public));

    // step 4 - client: calculate secret
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, cli_dh.calc_secret(cli_secret));

    // step 5 - server: read public key of client
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                   svr_dh.read_public(switch_public.data(), switch_public.size()));

    // step 6 - server: calculate secret
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh.calc_secret(svr_secret));

    // DH process done
    CASE_EXPECT_EQ(cli_secret.size(), svr_secret.size());
    if (cli_secret.size() == svr_secret.size()) {
      CASE_EXPECT_EQ(0, memcmp(cli_secret.data(), svr_secret.data(), svr_secret.size()));
    }
    CASE_EXPECT_GT(cli_secret.size(), 0);
    key_bits = cli_secret.size();
  }

  CASE_MSG_INFO() << "Test DH algorithm " << test_times << " times, key len " << key_bits << " bits. " << std::endl;
}

CASE_TEST(crypto_dh, dh_invalid_pem_resets_context_cleanly) {
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL)
  if (!openssl_test_inited_for_dh) {
    openssl_test_inited_for_dh = std::make_shared<openssl_test_init_wrapper_for_dh>();
  }
#  endif

  atfw::util::crypto::dh::shared_context::ptr_t svr_shctx = atfw::util::crypto::dh::shared_context::create();

  // Existing non-PEM file must fail decoding, release resources, and reset context state.
  atfw::util::crypto::dh::error_code_t invalid_ret = svr_shctx->init(__FILE__);
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
  CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kInitDhparam, invalid_ret);
#  else
  CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kReadDhparamFile, invalid_ret);
#  endif
  CASE_EXPECT_EQ(atfw::util::crypto::dh::method_t::kInvalid, svr_shctx->get_method());

  // After a failed init, the same shared_context can still be initialized with valid DH params.
  std::string dir;
  CASE_EXPECT_TRUE(atfw::util::file_system::dirname(__FILE__, 0, dir, 2));
  dir += atfw::util::file_system::DIRECTORY_SEPARATOR;
  dir += "resource";
  dir += atfw::util::file_system::DIRECTORY_SEPARATOR;
  dir += "test-dhparam.pem";

  CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_shctx->init(dir.c_str()));
  CASE_EXPECT_EQ(atfw::util::crypto::dh::method_t::kDh, svr_shctx->get_method());

  atfw::util::crypto::dh svr_dh;
  CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh.init(svr_shctx));
  std::vector<unsigned char> switch_params;
  CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh.make_params(switch_params));
  CASE_EXPECT_GT(switch_params.size(), 0u);
}
#endif

CASE_TEST(crypto_dh, ecdh) {
#if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
    defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  if (!openssl_test_inited_for_dh) {
    openssl_test_inited_for_dh = std::make_shared<openssl_test_init_wrapper_for_dh>();
  }
#endif

  int test_times = 16;
  // 单元测试多次以定位openssl是否内存泄漏的问题
  std::vector<std::string> all_curves;
  for (const std::string &name : atfw::util::crypto::dh::get_all_curve_names()) {
    if (0 == name.compare(0, 5, "ecdh:")) {
      all_curves.push_back(name);
    }
  }

  clock_t min_cost_clock = 0;
  clock_t max_cost_clock = 0;
  size_t min_cost_idx = 0;
  size_t min_cost_bits = 0;
  size_t max_cost_idx = 0;
  size_t max_cost_bits = 0;
  for (size_t curve_idx = 0; curve_idx < all_curves.size(); ++curve_idx) {
    CASE_MSG_INFO() << "Test ECDH algorithm " << all_curves[curve_idx] << std::endl;
    clock_t beg_time_clk = clock();
    int left_times = test_times;
    size_t secret_bits = 0;
    while (left_times-- > 0) {
      // client shared context & dh
      atfw::util::crypto::dh cli_dh;

      // server shared context & dh
      atfw::util::crypto::dh svr_dh;

      // server - init: read and setup server dh params
      {
        atfw::util::crypto::dh::shared_context::ptr_t svr_shctx = atfw::util::crypto::dh::shared_context::create();
        CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_shctx->init(all_curves[curve_idx].c_str()));
        CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh.init(svr_shctx));
      }

      // client - init: read and setup client shared context
      {
        atfw::util::crypto::dh::shared_context::ptr_t cli_shctx = atfw::util::crypto::dh::shared_context::create();
        CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                       cli_shctx->init(atfw::util::crypto::dh::method_t::kEcdh));
        CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, cli_dh.init(cli_shctx));
      }

      std::vector<unsigned char> switch_params;
      std::vector<unsigned char> switch_public;
      std::vector<unsigned char> cli_secret;
      std::vector<unsigned char> svr_secret;

      // step 1 - server: make private key and public key
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh.make_params(switch_params));

      // step 2 - client: read dhparam and public key of server
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                     cli_dh.read_params(switch_params.data(), switch_params.size()));

      // step 3 - client: make public key
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, cli_dh.make_public(switch_public));

      // step 4 - client: calculate secret
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, cli_dh.calc_secret(cli_secret));

      // step 5 - server: read public key of client
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                     svr_dh.read_public(switch_public.data(), switch_public.size()));

      // step 6 - server: calculate secret
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh.calc_secret(svr_secret));

      // DH process done
      CASE_EXPECT_EQ(cli_secret.size(), svr_secret.size());
      if (cli_secret.size() == svr_secret.size()) {
        CASE_EXPECT_EQ(0, memcmp(cli_secret.data(), svr_secret.data(), svr_secret.size()));
      }
      secret_bits = cli_secret.size();
      CASE_EXPECT_GT(secret_bits, 0);
    }

    clock_t end_time_clk = clock();
    if (0 == curve_idx) {
      min_cost_clock = end_time_clk - beg_time_clk;
      max_cost_clock = end_time_clk - beg_time_clk;
      min_cost_idx = 0;
      max_cost_idx = 0;
      min_cost_bits = secret_bits * 8;
      max_cost_bits = secret_bits * 8;
    } else {
      clock_t off_clk = end_time_clk - beg_time_clk;
      if (off_clk > max_cost_clock) {
        max_cost_clock = off_clk;
        max_cost_idx = curve_idx;
        max_cost_bits = secret_bits * 8;
      }
      if (off_clk < min_cost_clock) {
        min_cost_clock = off_clk;
        min_cost_idx = curve_idx;
        min_cost_bits = secret_bits * 8;
      }
    }
  }

  CASE_MSG_INFO() << "Test ECDH algorithm " << test_times << " times for " << all_curves.size() << " curves done. "
                  << std::endl;
  if (!all_curves.empty()) {
    CASE_MSG_INFO() << "  Fastest => " << all_curves[min_cost_idx] << " cost "
                    << (1000.0 * min_cost_clock / CLOCKS_PER_SEC / test_times) << "ms(avg.) key len " << min_cost_bits
                    << " bits. " << std::endl;
    CASE_MSG_INFO() << "  Slowest => " << all_curves[max_cost_idx] << " cost "
                    << (1000.0 * max_cost_clock / CLOCKS_PER_SEC / test_times) << "ms(avg.) key len " << max_cost_bits
                    << " bits. " << std::endl;
  }
}

CASE_TEST(crypto_dh, ecdh_alias_and_both_server) {
#if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
    defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  if (!openssl_test_inited_for_dh) {
    openssl_test_inited_for_dh = std::make_shared<openssl_test_init_wrapper_for_dh>();
  }
#endif

  int test_times = 16;
  // 单元测试多次以定位openssl是否内存泄漏的问题
  std::vector<std::string> all_curves = {"ecdh:P-256", "ecdh:p-384", "ecdh:p-521"};
  if (crypto_dh_test_has_curve("x25519")) {
    all_curves.push_back("ecdh:X25519");
  }

  clock_t min_cost_clock = 0;
  clock_t max_cost_clock = 0;
  size_t min_cost_idx = 0;
  size_t min_cost_bits = 0;
  size_t max_cost_idx = 0;
  size_t max_cost_bits = 0;
  for (size_t curve_idx = 0; curve_idx < all_curves.size(); ++curve_idx) {
    CASE_MSG_INFO() << "Test ECDH algorithm " << all_curves[curve_idx] << std::endl;
    clock_t beg_time_clk = clock();
    int left_times = test_times;
    size_t secret_bits = 0;
    while (left_times-- > 0) {
      // client shared context & dh
      atfw::util::crypto::dh svr_dh2;

      // server shared context & dh
      atfw::util::crypto::dh svr_dh1;

      // server - init: read and setup server dh params
      {
        atfw::util::crypto::dh::shared_context::ptr_t svr_shctx = atfw::util::crypto::dh::shared_context::create();
        CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_shctx->init(all_curves[curve_idx].c_str()));
        CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh1.init(svr_shctx));
      }

      // client - init: read and setup client shared context
      {
        atfw::util::crypto::dh::shared_context::ptr_t svr_shctx = atfw::util::crypto::dh::shared_context::create();
        CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_shctx->init(all_curves[curve_idx].c_str()));
        CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh2.init(svr_shctx));
      }

      std::vector<unsigned char> switch_params;
      std::vector<unsigned char> switch_public_svr1;
      std::vector<unsigned char> switch_public_svr2;
      std::vector<unsigned char> svr1_secret;
      std::vector<unsigned char> svr2_secret;

      // step 1 - server: make private key and public key
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh1.make_params(switch_params));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh2.make_params(switch_params));

      // step 2 - server: make and export public key
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh1.make_public(switch_public_svr1));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh2.make_public(switch_public_svr2));

      // step 3 - server: read remote public
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                     svr_dh1.read_public(switch_public_svr2.data(), switch_public_svr2.size()));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                     svr_dh2.read_public(switch_public_svr1.data(), switch_public_svr1.size()));

      // step 4 - client: calculate secret
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh2.calc_secret(svr2_secret));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh1.calc_secret(svr1_secret));

      // DH process done
      CASE_EXPECT_EQ(svr2_secret.size(), svr1_secret.size());
      if (svr2_secret.size() == svr1_secret.size()) {
        CASE_EXPECT_EQ(0, memcmp(svr2_secret.data(), svr1_secret.data(), svr1_secret.size()));
      }
      secret_bits = svr2_secret.size();
      CASE_EXPECT_GT(secret_bits, 0);
    }

    clock_t end_time_clk = clock();
    if (0 == curve_idx) {
      min_cost_clock = end_time_clk - beg_time_clk;
      max_cost_clock = end_time_clk - beg_time_clk;
      min_cost_idx = 0;
      max_cost_idx = 0;
      min_cost_bits = secret_bits * 8;
      max_cost_bits = secret_bits * 8;
    } else {
      clock_t off_clk = end_time_clk - beg_time_clk;
      if (off_clk > max_cost_clock) {
        max_cost_clock = off_clk;
        max_cost_idx = curve_idx;
        max_cost_bits = secret_bits * 8;
      }
      if (off_clk < min_cost_clock) {
        min_cost_clock = off_clk;
        min_cost_idx = curve_idx;
        min_cost_bits = secret_bits * 8;
      }
    }
  }

  CASE_MSG_INFO() << "Test ECDH algorithm " << test_times << " times for " << all_curves.size() << " curves done. "
                  << std::endl;
  if (!all_curves.empty()) {
    CASE_MSG_INFO() << "  Fastest => " << all_curves[min_cost_idx] << " cost "
                    << (1000.0 * min_cost_clock / CLOCKS_PER_SEC / test_times) << "ms(avg.) key len " << min_cost_bits
                    << " bits. " << std::endl;
    CASE_MSG_INFO() << "  Slowest => " << all_curves[max_cost_idx] << " cost "
                    << (1000.0 * max_cost_clock / CLOCKS_PER_SEC / test_times) << "ms(avg.) key len " << max_cost_bits
                    << " bits. " << std::endl;
  }
}

#if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) && defined(OPENSSL_VERSION_NUMBER) && \
    OPENSSL_VERSION_NUMBER >= 0x30500000L
#  define CRYPTO_DH_TEST_EXPECT_MLKEM_512 1
#  define CRYPTO_DH_TEST_EXPECT_MLKEM_768 1
#  define CRYPTO_DH_TEST_EXPECT_MLKEM_1024 1
#  define CRYPTO_DH_TEST_EXPECT_X25519_MLKEM_768 1
#  define CRYPTO_DH_TEST_EXPECT_SECP256R1_MLKEM_768 1
#  define CRYPTO_DH_TEST_EXPECT_SECP384R1_MLKEM_1024 1
#elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL) && defined(__has_include)
#  if __has_include(<openssl/mlkem.h>)
#    define CRYPTO_DH_TEST_EXPECT_MLKEM_512 0
#    define CRYPTO_DH_TEST_EXPECT_MLKEM_768 1
#    define CRYPTO_DH_TEST_EXPECT_MLKEM_1024 1
#    define CRYPTO_DH_TEST_EXPECT_X25519_MLKEM_768 1
#    define CRYPTO_DH_TEST_EXPECT_SECP256R1_MLKEM_768 CRYPTO_DH_TEST_EXPECT_SECP256R1
#    define CRYPTO_DH_TEST_EXPECT_SECP384R1_MLKEM_1024 CRYPTO_DH_TEST_EXPECT_SECP384R1
#  else
#    define CRYPTO_DH_TEST_EXPECT_MLKEM_512 0
#    define CRYPTO_DH_TEST_EXPECT_MLKEM_768 0
#    define CRYPTO_DH_TEST_EXPECT_MLKEM_1024 0
#    define CRYPTO_DH_TEST_EXPECT_X25519_MLKEM_768 0
#    define CRYPTO_DH_TEST_EXPECT_SECP256R1_MLKEM_768 0
#    define CRYPTO_DH_TEST_EXPECT_SECP384R1_MLKEM_1024 0
#  endif
#elif defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) && defined(__has_include)
#  if __has_include(<openssl/mlkem.h>)
#    define CRYPTO_DH_TEST_EXPECT_MLKEM_512 0
#    define CRYPTO_DH_TEST_EXPECT_MLKEM_768 1
#    define CRYPTO_DH_TEST_EXPECT_MLKEM_1024 1
#    define CRYPTO_DH_TEST_EXPECT_X25519_MLKEM_768 CRYPTO_DH_TEST_EXPECT_X25519
#    define CRYPTO_DH_TEST_EXPECT_SECP256R1_MLKEM_768 CRYPTO_DH_TEST_EXPECT_SECP256R1
#    define CRYPTO_DH_TEST_EXPECT_SECP384R1_MLKEM_1024 CRYPTO_DH_TEST_EXPECT_SECP384R1
#  else
#    define CRYPTO_DH_TEST_EXPECT_MLKEM_512 0
#    define CRYPTO_DH_TEST_EXPECT_MLKEM_768 0
#    define CRYPTO_DH_TEST_EXPECT_MLKEM_1024 0
#    define CRYPTO_DH_TEST_EXPECT_X25519_MLKEM_768 0
#    define CRYPTO_DH_TEST_EXPECT_SECP256R1_MLKEM_768 0
#    define CRYPTO_DH_TEST_EXPECT_SECP384R1_MLKEM_1024 0
#  endif
#else
#  define CRYPTO_DH_TEST_EXPECT_MLKEM_512 0
#  define CRYPTO_DH_TEST_EXPECT_MLKEM_768 0
#  define CRYPTO_DH_TEST_EXPECT_MLKEM_1024 0
#  define CRYPTO_DH_TEST_EXPECT_X25519_MLKEM_768 0
#  define CRYPTO_DH_TEST_EXPECT_SECP256R1_MLKEM_768 0
#  define CRYPTO_DH_TEST_EXPECT_SECP384R1_MLKEM_1024 0
#endif

namespace {
static bool crypto_dh_test_has_kem(const char *name) {
  const std::vector<std::string> &all_names = atfw::util::crypto::dh::get_all_curve_names();
  size_t name_length = strlen(name);
  for (const std::string &kem_name : all_names) {
    if (kem_name.size() != name_length + 4 || kem_name.compare(0, 4, "kem:") != 0) {
      continue;
    }

    bool match = true;
    for (size_t i = 0; i < name_length; ++i) {
      char lhs = kem_name[4 + i];
      char rhs = name[i];
      if (lhs >= 'A' && lhs <= 'Z') {
        lhs = static_cast<char>(lhs - 'A' + 'a');
      }
      if (rhs >= 'A' && rhs <= 'Z') {
        rhs = static_cast<char>(rhs - 'A' + 'a');
      }
      if (lhs != rhs) {
        match = false;
        break;
      }
    }
    if (match) {
      return true;
    }
  }
  return false;
}
}  // namespace

CASE_TEST(crypto_dh, get_all_kem_names) {
#if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
    defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  if (!openssl_test_inited_for_dh) {
    openssl_test_inited_for_dh = std::make_shared<openssl_test_init_wrapper_for_dh>();
  }
#endif

  const std::vector<std::string> &all_names = atfw::util::crypto::dh::get_all_curve_names();
  std::vector<std::string> all_kems;
  std::stringstream ss;
  bool seen_ecdh = false;
  for (const std::string &entry : all_names) {
    if (0 == entry.compare(0, 4, "kem:")) {
      // KEM algorithms must always be ordered before classical ECDH curves.
      CASE_EXPECT_FALSE(seen_ecdh);
      if (!all_kems.empty()) {
        ss << ",";
      }
      ss << entry;
      all_kems.push_back(entry);
    } else {
      CASE_EXPECT_EQ(0, entry.compare(0, 5, "ecdh:"));
      seen_ecdh = true;
    }
  }
  CASE_MSG_INFO() << "All KEMs (via get_all_curve_names): " << ss.str() << std::endl;

  // Verify supported KEMs follow default preference order:
  // hybrid ML-KEM (balanced performance + security) -> pure ML-KEM (Level 3 -> Level 5 -> Level 1).
  const char *const expected_kem_order[] = {
      "kem:x25519mlkem768", "kem:secp256r1mlkem768", "kem:secp384r1mlkem1024",
      "kem:ml-kem-768",     "kem:ml-kem-1024",       "kem:ml-kem-512",
  };
  const size_t expected_kem_order_count = sizeof(expected_kem_order) / sizeof(expected_kem_order[0]);
  size_t next_expected_idx = 0;
  for (const std::string &kem_name : all_kems) {
    bool matched = false;
    while (next_expected_idx < expected_kem_order_count) {
      if (kem_name == expected_kem_order[next_expected_idx]) {
        matched = true;
        ++next_expected_idx;
        break;
      }
      ++next_expected_idx;
    }
    CASE_EXPECT_TRUE(matched);
  }

#if CRYPTO_DH_TEST_EXPECT_MLKEM_768
  CASE_EXPECT_NE(0, all_kems.size());
#endif
#if CRYPTO_DH_TEST_EXPECT_X25519_MLKEM_768
  CASE_EXPECT_FALSE(all_names.empty());
  if (!all_names.empty()) {
    CASE_EXPECT_EQ(std::string("kem:x25519mlkem768"), all_names.front());
  }
#endif
}

CASE_TEST(crypto_dh, kem_algorithm_adaptation) {
#if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
    defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  if (!openssl_test_inited_for_dh) {
    openssl_test_inited_for_dh = std::make_shared<openssl_test_init_wrapper_for_dh>();
  }
#endif

  struct kem_case {
    const char *name;
    bool expected;
    size_t public_key_size;
    size_t ciphertext_size;
    size_t shared_secret_size;
  };
  const kem_case cases[] = {
      {"ml-kem-512", CRYPTO_DH_TEST_EXPECT_MLKEM_512 != 0, 800, 768, 32},
      {"ml-kem-768", CRYPTO_DH_TEST_EXPECT_MLKEM_768 != 0, 1184, 1088, 32},
      {"ml-kem-1024", CRYPTO_DH_TEST_EXPECT_MLKEM_1024 != 0, 1568, 1568, 32},
      {"x25519mlkem768", CRYPTO_DH_TEST_EXPECT_X25519_MLKEM_768 != 0, 1216, 1120, 64},
      {"secp256r1mlkem768", CRYPTO_DH_TEST_EXPECT_SECP256R1_MLKEM_768 != 0, 1249, 1153, 64},
      {"secp384r1mlkem1024", CRYPTO_DH_TEST_EXPECT_SECP384R1_MLKEM_1024 != 0, 1665, 1665, 80},
  };

  size_t available_count = 0;
  size_t exchange_ok = 0;
  const int repeat_times = 8;
  atfw::util::crypto::dh::shared_context::ptr_t client_shared_ctx;

  for (const kem_case &test_case : cases) {
    bool available = crypto_dh_test_has_kem(test_case.name);
    CASE_MSG_INFO() << "Algorithm kem:" << test_case.name << " => expected=" << (test_case.expected ? "yes" : "no")
                    << ", available=" << (available ? "yes" : "no") << std::endl;
    if (test_case.expected) {
      CASE_EXPECT_TRUE(available);
    }
    if (!available) {
      continue;
    }

    ++available_count;
    if (!client_shared_ctx) {
      client_shared_ctx = atfw::util::crypto::dh::shared_context::create();
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                     client_shared_ctx->init(atfw::util::crypto::dh::method_t::kKem));
    }
    std::string full_name = std::string("kem:") + test_case.name;
    atfw::util::crypto::dh::shared_context::ptr_t shared_ctx = atfw::util::crypto::dh::shared_context::create();
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, shared_ctx->init(full_name.c_str()));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::method_t::kKem, shared_ctx->get_method());

    // 1. Static-configure KEM roundtrip via standard make_params/make_public/read_public/calc_secret APIs
    atfw::util::crypto::dh::secret_buffer previous_secret;
    bool all_raw_ok = true;
    for (int round = 0; round < repeat_times; ++round) {
      atfw::util::crypto::dh initiator_dh;
      atfw::util::crypto::dh responder_dh;
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, initiator_dh.init(shared_ctx));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, responder_dh.init(shared_ctx));

      std::vector<unsigned char> dummy_params;
      std::vector<unsigned char> public_key;
      std::vector<unsigned char> ciphertext;
      atfw::util::crypto::dh::secret_buffer responder_secret;
      atfw::util::crypto::dh::secret_buffer initiator_secret;

      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, initiator_dh.make_params(dummy_params));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, initiator_dh.make_public(public_key));
      CASE_EXPECT_EQ(test_case.public_key_size, public_key.size());

      // Responder reads peer ek and outputs encapsulated ciphertext via read_public(..., &ciphertext), then calc_secret
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                     responder_dh.read_public(public_key.data(), public_key.size(), &ciphertext));
      CASE_EXPECT_EQ(test_case.ciphertext_size, ciphertext.size());
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, responder_dh.calc_secret(responder_secret));
      CASE_EXPECT_EQ(test_case.shared_secret_size, responder_secret.size());

      // Initiator decapsulates directly via calc_secret(secret, ct, ct_len) on even rounds,
      // and via read_public(ct, ct_len) + calc_secret(secret) on odd rounds.
      if (0 == round) {
        initiator_secret = atfw::util::crypto::dh::secret_buffer(ciphertext.size());
        if (!ciphertext.empty()) {
          memcpy(initiator_secret.data(), ciphertext.data(), ciphertext.size());
        }
        CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                       initiator_dh.calc_secret(initiator_secret, initiator_secret.data(), initiator_secret.size()));
      } else if (0 == (round % 2)) {
        CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                       initiator_dh.calc_secret(initiator_secret, ciphertext.data(), ciphertext.size()));
      } else {
        CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                       initiator_dh.read_public(ciphertext.data(), ciphertext.size()));
        CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, initiator_dh.calc_secret(initiator_secret));
      }
      CASE_EXPECT_EQ(test_case.shared_secret_size, initiator_secret.size());

      if (initiator_secret.size() != responder_secret.size() ||
          0 != memcmp(initiator_secret.data(), responder_secret.data(), responder_secret.size())) {
        all_raw_ok = false;
      }
      CASE_EXPECT_EQ(initiator_secret.size(), responder_secret.size());
      if (initiator_secret.size() == responder_secret.size() && !initiator_secret.empty()) {
        CASE_EXPECT_EQ(0, memcmp(initiator_secret.data(), responder_secret.data(), responder_secret.size()));
      }

      if (!previous_secret.empty() && previous_secret.size() == initiator_secret.size()) {
        CASE_EXPECT_NE(0, memcmp(previous_secret.data(), initiator_secret.data(), initiator_secret.size()));
      }
      previous_secret = std::move(initiator_secret);
    }

    // 2. Framed TLS-style KEM handshake roundtrip (make_params -> read_params -> make_public -> calc_secret)
    bool framed_ok = false;
    {
      atfw::util::crypto::dh server_dh;
      atfw::util::crypto::dh client_dh;
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, server_dh.init(shared_ctx));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, client_dh.init(client_shared_ctx));

      std::vector<unsigned char> switch_params;
      std::vector<unsigned char> switch_public;
      atfw::util::crypto::dh::secret_buffer client_secret;
      atfw::util::crypto::dh::secret_buffer server_secret;

      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, server_dh.make_params(switch_params));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kAlreadyInited, server_dh.init(shared_ctx));
      CASE_EXPECT_EQ(5 + test_case.public_key_size, switch_params.size());

      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                     client_dh.read_params(switch_params.data(), switch_params.size()));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, client_dh.make_public(switch_public));
      CASE_EXPECT_EQ(test_case.ciphertext_size, switch_public.size());
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, client_dh.calc_secret(client_secret));

      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                     server_dh.read_public(switch_public.data(), switch_public.size()));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, server_dh.calc_secret(server_secret));

      CASE_EXPECT_EQ(test_case.shared_secret_size, client_secret.size());
      CASE_EXPECT_EQ(client_secret.size(), server_secret.size());
      if (client_secret.size() == server_secret.size() && !client_secret.empty()) {
        CASE_EXPECT_EQ(0, memcmp(client_secret.data(), server_secret.data(), server_secret.size()));
        framed_ok = (0 == memcmp(client_secret.data(), server_secret.data(), server_secret.size()));
      }
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, server_dh.close());
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kNotInited, server_dh.calc_secret(server_secret));
      CASE_EXPECT_TRUE(server_secret.empty());
    }

    if (all_raw_ok && framed_ok) {
      ++exchange_ok;
    }
    CASE_MSG_INFO() << "  Exchange kem:" << test_case.name << " => ek=" << test_case.public_key_size
                    << "B, ct=" << test_case.ciphertext_size << "B, ss=" << test_case.shared_secret_size << "B"
                    << std::endl;
  }

  CASE_MSG_INFO() << "KEM adaptation: " << available_count << " algorithms available, " << exchange_ok
                  << " key exchanges passed." << std::endl;
  CASE_EXPECT_EQ(available_count, exchange_ok);
}

CASE_TEST(crypto_dh, kem_alias_and_errors) {
#if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
    defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  if (!openssl_test_inited_for_dh) {
    openssl_test_inited_for_dh = std::make_shared<openssl_test_init_wrapper_for_dh>();
  }
#endif

  // Unknown KEM algorithm must fail with kNotSupport.
  {
    atfw::util::crypto::dh::shared_context::ptr_t invalid_ctx = atfw::util::crypto::dh::shared_context::create();
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kNotSupport, invalid_ctx->init("kem:ml-kem-9999"));
  }

  // Uninitialized dh rejects KEM read_public / calc_secret calls with kNotInited.
  {
    atfw::util::crypto::dh uninit_dh;
    std::vector<unsigned char> output;
    std::vector<unsigned char> secret;
    unsigned char dummy[32] = {};
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kNotInited, uninit_dh.make_public(output));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kNotInited,
                   uninit_dh.read_public(dummy, sizeof(dummy), &output));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kNotInited,
                   uninit_dh.calc_secret(secret, dummy, sizeof(dummy)));
  }

  // Case-insensitive alias tests.
  struct alias_case {
    const char *canonical;
    const char *alias;
  };
  const alias_case aliases[] = {
      {"ml-kem-512", "kem:MLKEM512"},
      {"ml-kem-768", "kem:ML-KEM-768"},
      {"ml-kem-1024", "kem:mlkem1024"},
      {"x25519mlkem768", "kem:X25519-ML-KEM-768"},
      {"secp256r1mlkem768", "kem:p-256-ml-kem-768"},
      {"secp384r1mlkem1024", "kem:P-384-ML-KEM-1024"},
  };
  for (const alias_case &item : aliases) {
    if (!crypto_dh_test_has_kem(item.canonical)) {
      continue;
    }
    atfw::util::crypto::dh::shared_context::ptr_t alias_ctx = atfw::util::crypto::dh::shared_context::create();
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, alias_ctx->init(item.alias));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::method_t::kKem, alias_ctx->get_method());

    atfw::util::crypto::dh initiator_dh;
    atfw::util::crypto::dh responder_dh;
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, initiator_dh.init(alias_ctx));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, responder_dh.init(alias_ctx));

    std::vector<unsigned char> dummy_params;
    std::vector<unsigned char> public_key;
    std::vector<unsigned char> ciphertext;
    std::vector<unsigned char> secret_a;
    std::vector<unsigned char> secret_b;
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, initiator_dh.make_params(dummy_params));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, initiator_dh.make_public(public_key));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                   responder_dh.read_public(public_key.data(), public_key.size(), &ciphertext));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, responder_dh.calc_secret(secret_a));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                   initiator_dh.calc_secret(secret_b, ciphertext.data(), ciphertext.size()));
    CASE_EXPECT_EQ(secret_a.size(), secret_b.size());
    if (secret_a.size() == secret_b.size() && !secret_a.empty()) {
      CASE_EXPECT_EQ(0, memcmp(secret_a.data(), secret_b.data(), secret_a.size()));
    }
  }

  // Error boundaries and implicit-rejection / tampering checks on Pure ML-KEM-768 and Hybrid X25519MLKEM768.
  const char *tamper_targets[] = {"ml-kem-768", "x25519mlkem768"};
  for (const char *target_name : tamper_targets) {
    if (!crypto_dh_test_has_kem(target_name)) {
      continue;
    }

    std::string full_name = std::string("kem:") + target_name;
    atfw::util::crypto::dh::shared_context::ptr_t shared_ctx = atfw::util::crypto::dh::shared_context::create();
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, shared_ctx->init(full_name.c_str()));

    atfw::util::crypto::dh initiator_dh;
    atfw::util::crypto::dh responder_dh;
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, initiator_dh.init(shared_ctx));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, responder_dh.init(shared_ctx));

    // calc_secret decapsulation before make_params must fail with kNotInited.
    std::vector<unsigned char> secret_before_keygen;
    unsigned char dummy_ciphertext[32] = {};
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kNotInited,
                   initiator_dh.calc_secret(secret_before_keygen, dummy_ciphertext, sizeof(dummy_ciphertext)));

    // Generate valid keypair and ciphertext.
    std::vector<unsigned char> dummy_params;
    std::vector<unsigned char> public_key;
    std::vector<unsigned char> ciphertext;
    std::vector<unsigned char> responder_secret;
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, initiator_dh.make_params(dummy_params));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, initiator_dh.make_public(public_key));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                   responder_dh.read_public(public_key.data(), public_key.size(), &ciphertext));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, responder_dh.calc_secret(responder_secret));

    // Null / empty / wrong-length peer public key must fail encapsulation via read_public(..., &bad_ciphertext).
    std::vector<unsigned char> bad_ciphertext;
    std::vector<unsigned char> bad_secret;
    CASE_EXPECT_FALSE(public_key.empty());
    CASE_EXPECT_FALSE(ciphertext.empty());
    CASE_EXPECT_FALSE(responder_secret.empty());
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kInvalidParam,
                   responder_dh.read_public(nullptr, public_key.size(), &bad_ciphertext));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kInvalidParam,
                   responder_dh.read_public(public_key.data(), 0, &bad_ciphertext));
    if (!public_key.empty()) {
      CASE_EXPECT_NE(atfw::util::crypto::dh::error_code_t::kOk,
                     responder_dh.read_public(public_key.data(), public_key.size() - 1, &bad_ciphertext));
    }
    std::vector<unsigned char> oversized_public_key = public_key;
    oversized_public_key.push_back(0x00);
    CASE_EXPECT_NE(atfw::util::crypto::dh::error_code_t::kOk,
                   responder_dh.read_public(oversized_public_key.data(), oversized_public_key.size(), &bad_ciphertext));

    // Null / empty / wrong-length ciphertext must fail decapsulation via calc_secret(..., ct, ct_len).
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kInvalidParam,
                   initiator_dh.calc_secret(bad_secret, nullptr, ciphertext.size()));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kInvalidParam,
                   initiator_dh.calc_secret(bad_secret, ciphertext.data(), 0));
    if (!ciphertext.empty()) {
      CASE_EXPECT_NE(atfw::util::crypto::dh::error_code_t::kOk,
                     initiator_dh.calc_secret(bad_secret, ciphertext.data(), ciphertext.size() - 1));
    }
    std::vector<unsigned char> oversized_ciphertext = ciphertext;
    oversized_ciphertext.push_back(0x00);
    CASE_EXPECT_NE(atfw::util::crypto::dh::error_code_t::kOk,
                   initiator_dh.calc_secret(bad_secret, oversized_ciphertext.data(), oversized_ciphertext.size()));

    // Tampered valid-length ciphertext: either fails or yields a DIFFERENT secret (FIPS 203 implicit rejection).
    if (!ciphertext.empty()) {
      std::vector<unsigned char> tampered_head = ciphertext;
      tampered_head[0] ^= 0xFF;
      std::vector<unsigned char> tampered_head_secret;
      atfw::util::crypto::dh::error_code_t head_result =
          initiator_dh.calc_secret(tampered_head_secret, tampered_head.data(), tampered_head.size());
      if (atfw::util::crypto::dh::error_code_t::kOk == head_result) {
        CASE_EXPECT_EQ(responder_secret.size(), tampered_head_secret.size());
        if (responder_secret.size() == tampered_head_secret.size() && !responder_secret.empty()) {
          CASE_EXPECT_NE(0, memcmp(responder_secret.data(), tampered_head_secret.data(), responder_secret.size()));
        }
      }

      std::vector<unsigned char> tampered_tail = ciphertext;
      tampered_tail[tampered_tail.size() - 1] ^= 0x01;
      std::vector<unsigned char> tampered_tail_secret;
      atfw::util::crypto::dh::error_code_t tail_result =
          initiator_dh.calc_secret(tampered_tail_secret, tampered_tail.data(), tampered_tail.size());
      if (atfw::util::crypto::dh::error_code_t::kOk == tail_result) {
        CASE_EXPECT_EQ(responder_secret.size(), tampered_tail_secret.size());
        if (responder_secret.size() == tampered_tail_secret.size() && !responder_secret.empty()) {
          CASE_EXPECT_NE(0, memcmp(responder_secret.data(), tampered_tail_secret.data(), responder_secret.size()));
        }
      }
    }
  }

  // Framed read_params mismatch & malformed buffer checks.
  if (crypto_dh_test_has_kem("ml-kem-768") && crypto_dh_test_has_kem("ml-kem-1024")) {
    atfw::util::crypto::dh::shared_context::ptr_t ctx_768 = atfw::util::crypto::dh::shared_context::create();
    atfw::util::crypto::dh::shared_context::ptr_t ctx_1024 = atfw::util::crypto::dh::shared_context::create();
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, ctx_768->init("kem:ml-kem-768"));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, ctx_1024->init("kem:ml-kem-1024"));

    atfw::util::crypto::dh server_dh;
    atfw::util::crypto::dh mismatched_client_dh;
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, server_dh.init(ctx_768));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, mismatched_client_dh.init(ctx_1024));

    std::vector<unsigned char> switch_params;
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, server_dh.make_params(switch_params));

    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kAlgorithmMismatch,
                   mismatched_client_dh.read_params(switch_params.data(), switch_params.size()));

    // Truncated switch_params & switch_public must fail cleanly.
    atfw::util::crypto::dh::shared_context::ptr_t generic_client_ctx = atfw::util::crypto::dh::shared_context::create();
    atfw::util::crypto::dh generic_client_dh;
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                   generic_client_ctx->init(atfw::util::crypto::dh::method_t::kKem));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, generic_client_dh.init(generic_client_ctx));

    CASE_EXPECT_GT(switch_params.size(), static_cast<size_t>(4));
    if (switch_params.size() > 4) {
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kInitDhReadParam,
                     generic_client_dh.read_params(switch_params.data(), 4));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kInitDhReadParam,
                     generic_client_dh.read_params(switch_params.data(), switch_params.size() - 1));
    }

    unsigned char truncated_public[1] = {0x00};
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kInvalidParam,
                   server_dh.read_public(truncated_public, sizeof(truncated_public)));
  }

  // Wire-layout cross-verification for TLS 1.3 Hybrid KEMs (RFC 10024 / draft-ietf-tls-ecdhe-mlkem):
  //   - X25519MLKEM768:     ek = MLKEM768.ek (1184B) || X25519.pk (32B)
  //                         ct = MLKEM768.ct (1088B) || X25519.pk (32B)
  //                         ss = MLKEM768.ss (32B)   || X25519.ss (32B)
  //   - SecP256r1MLKEM768:  ek = P256.pk (65B, 0x04...) || MLKEM768.ek (1184B)
  //   - SecP384r1MLKEM1024: ek = P384.pk (97B, 0x04...) || MLKEM1024.ek (1568B)
  if (crypto_dh_test_has_kem("x25519mlkem768") && crypto_dh_test_has_kem("ml-kem-768") &&
      crypto_dh_test_has_curve("x25519")) {
    atfw::util::crypto::dh::shared_context::ptr_t hybrid_ctx = atfw::util::crypto::dh::shared_context::create();
    atfw::util::crypto::dh::shared_context::ptr_t mlkem_ctx = atfw::util::crypto::dh::shared_context::create();
    atfw::util::crypto::dh::shared_context::ptr_t x25519_ctx = atfw::util::crypto::dh::shared_context::create();
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, hybrid_ctx->init("kem:x25519mlkem768"));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, mlkem_ctx->init("kem:ml-kem-768"));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, x25519_ctx->init("ecdh:x25519"));

    atfw::util::crypto::dh hybrid_initiator;
    atfw::util::crypto::dh mlkem_responder;
    atfw::util::crypto::dh x25519_responder;
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, hybrid_initiator.init(hybrid_ctx));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, mlkem_responder.init(mlkem_ctx));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, x25519_responder.init(x25519_ctx));

    std::vector<unsigned char> hybrid_params;
    std::vector<unsigned char> hybrid_ek;
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, hybrid_initiator.make_params(hybrid_params));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, hybrid_initiator.make_public(hybrid_ek));
    CASE_EXPECT_EQ(static_cast<size_t>(1184 + 32), hybrid_ek.size());
    if (static_cast<size_t>(1184 + 32) == hybrid_ek.size()) {
      // Encapsulate against the ML-KEM-768 prefix (first 1184 bytes).
      std::vector<unsigned char> mlkem_ct;
      std::vector<unsigned char> mlkem_ss;
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                     mlkem_responder.read_public(hybrid_ek.data(), 1184, &mlkem_ct));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, mlkem_responder.calc_secret(mlkem_ss));
      CASE_EXPECT_EQ(static_cast<size_t>(1088), mlkem_ct.size());
      CASE_EXPECT_EQ(static_cast<size_t>(32), mlkem_ss.size());

      // Derive X25519 against the 32-byte X25519 suffix (framed with 1-byte length prefix for dh::read_public).
      std::vector<unsigned char> x25519_params;
      std::vector<unsigned char> x25519_pub_framed;
      std::vector<unsigned char> x25519_ss;
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, x25519_responder.make_params(x25519_params));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, x25519_responder.make_public(x25519_pub_framed));
      CASE_EXPECT_EQ(static_cast<size_t>(33), x25519_pub_framed.size());
      if (static_cast<size_t>(33) == x25519_pub_framed.size()) {
        CASE_EXPECT_EQ(static_cast<unsigned char>(32), x25519_pub_framed[0]);

        std::vector<unsigned char> peer_x25519_framed(33);
        peer_x25519_framed[0] = 32;
        memcpy(peer_x25519_framed.data() + 1, hybrid_ek.data() + 1184, 32);
        CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                       x25519_responder.read_public(peer_x25519_framed.data(), peer_x25519_framed.size()));
        CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, x25519_responder.calc_secret(x25519_ss));
        CASE_EXPECT_EQ(static_cast<size_t>(32), x25519_ss.size());

        // Assemble hybrid ciphertext = MLKEM768.ct || X25519.pk and decapsulate with native hybrid KEM.
        std::vector<unsigned char> composed_ct;
        composed_ct.reserve(mlkem_ct.size() + 32);
        composed_ct.insert(composed_ct.end(), mlkem_ct.begin(), mlkem_ct.end());
        composed_ct.insert(composed_ct.end(), x25519_pub_framed.begin() + 1, x25519_pub_framed.end());

        std::vector<unsigned char> expected_hybrid_ss;
        expected_hybrid_ss.reserve(64);
        expected_hybrid_ss.insert(expected_hybrid_ss.end(), mlkem_ss.begin(), mlkem_ss.end());
        expected_hybrid_ss.insert(expected_hybrid_ss.end(), x25519_ss.begin(), x25519_ss.end());

        std::vector<unsigned char> actual_hybrid_ss;
        CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                       hybrid_initiator.calc_secret(actual_hybrid_ss, composed_ct.data(), composed_ct.size()));
        CASE_EXPECT_EQ(expected_hybrid_ss.size(), actual_hybrid_ss.size());
        if (expected_hybrid_ss.size() == actual_hybrid_ss.size() && !expected_hybrid_ss.empty()) {
          CASE_EXPECT_EQ(0, memcmp(expected_hybrid_ss.data(), actual_hybrid_ss.data(), expected_hybrid_ss.size()));
        }
      }
    }
  }

  if (crypto_dh_test_has_kem("secp256r1mlkem768")) {
    atfw::util::crypto::dh::shared_context::ptr_t ctx = atfw::util::crypto::dh::shared_context::create();
    atfw::util::crypto::dh initiator;
    atfw::util::crypto::dh responder;
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, ctx->init("kem:secp256r1mlkem768"));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, initiator.init(ctx));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, responder.init(ctx));
    std::vector<unsigned char> params;
    std::vector<unsigned char> public_key;
    std::vector<unsigned char> ciphertext;
    std::vector<unsigned char> secret;
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, initiator.make_params(params));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, initiator.make_public(public_key));
    CASE_EXPECT_EQ(static_cast<size_t>(65 + 1184), public_key.size());
    if (!public_key.empty()) {
      CASE_EXPECT_EQ(static_cast<unsigned char>(0x04), public_key[0]);
    }
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                   responder.read_public(public_key.data(), public_key.size(), &ciphertext));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, responder.calc_secret(secret));
    CASE_EXPECT_EQ(static_cast<size_t>(65 + 1088), ciphertext.size());
    if (!ciphertext.empty()) {
      CASE_EXPECT_EQ(static_cast<unsigned char>(0x04), ciphertext[0]);
    }
  }

  if (crypto_dh_test_has_kem("secp384r1mlkem1024")) {
    atfw::util::crypto::dh::shared_context::ptr_t ctx = atfw::util::crypto::dh::shared_context::create();
    atfw::util::crypto::dh initiator;
    atfw::util::crypto::dh responder;
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, ctx->init("kem:secp384r1mlkem1024"));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, initiator.init(ctx));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, responder.init(ctx));
    std::vector<unsigned char> params;
    std::vector<unsigned char> public_key;
    std::vector<unsigned char> ciphertext;
    std::vector<unsigned char> secret;
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, initiator.make_params(params));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, initiator.make_public(public_key));
    CASE_EXPECT_EQ(static_cast<size_t>(97 + 1568), public_key.size());
    if (!public_key.empty()) {
      CASE_EXPECT_EQ(static_cast<unsigned char>(0x04), public_key[0]);
    }
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                   responder.read_public(public_key.data(), public_key.size(), &ciphertext));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, responder.calc_secret(secret));
    CASE_EXPECT_EQ(static_cast<size_t>(97 + 1568), ciphertext.size());
    if (!ciphertext.empty()) {
      CASE_EXPECT_EQ(static_cast<unsigned char>(0x04), ciphertext[0]);
    }
  }
}

CASE_TEST(crypto_dh, kem_repeated_rekey_and_close_reuse) {
#if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
    defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  if (!openssl_test_inited_for_dh) {
    openssl_test_inited_for_dh = std::make_shared<openssl_test_init_wrapper_for_dh>();
  }
#endif

  const char *targets[] = {"x25519mlkem768", "secp256r1mlkem768", "secp384r1mlkem1024", "ml-kem-768", "ml-kem-1024"};
  for (const char *target_name : targets) {
    if (!crypto_dh_test_has_kem(target_name)) {
      continue;
    }

    auto server_ctx = atfw::util::crypto::dh::shared_context::create();
    auto client_ctx = atfw::util::crypto::dh::shared_context::create();
    std::string full_name = std::string("kem:") + target_name;
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, server_ctx->init(full_name.c_str()));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, client_ctx->init(atfw::util::crypto::dh::method_t::kKem));

    atfw::util::crypto::dh server_dh;
    atfw::util::crypto::dh client_dh;

    // Exercise repeated key generation, read_params replacement, failed read_public/encap, and close/re-init cycles
    // on the same dh instances so ASan/LSan verifies zero leaks or dangling handles across every backend.
    for (int cycle = 0; cycle < 3; ++cycle) {
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, server_dh.init(server_ctx));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, client_dh.init(client_ctx));

      std::vector<unsigned char> params_first;
      std::vector<unsigned char> params_second;
      std::vector<unsigned char> ct_first;
      std::vector<unsigned char> ct_second;
      atfw::util::crypto::dh::secret_buffer client_secret;
      atfw::util::crypto::dh::secret_buffer server_secret;

      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, server_dh.make_params(params_first));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, server_dh.make_params(params_second));

      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                     client_dh.read_params(params_first.data(), params_first.size()));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                     client_dh.read_params(params_second.data(), params_second.size()));

      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, client_dh.make_public(ct_first));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, client_dh.make_public(ct_second));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, client_dh.calc_secret(client_secret));

      // Self-aliased read_public(buf.data(), buf.size(), &buf) in responder mode must also succeed cleanly.
      atfw::util::crypto::dh responder_dh;
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, responder_dh.init(server_ctx));
      std::vector<unsigned char> aliased_buf;
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, server_dh.make_public(aliased_buf));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                     responder_dh.read_public(aliased_buf.data(), aliased_buf.size(), &aliased_buf));
      atfw::util::crypto::dh::secret_buffer responder_secret;
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, responder_dh.calc_secret(responder_secret));
      atfw::util::crypto::dh::secret_buffer server_alias_secret;
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                     server_dh.calc_secret(server_alias_secret, aliased_buf.data(), aliased_buf.size()));
      CASE_EXPECT_EQ(responder_secret.size(), server_alias_secret.size());
      if (responder_secret.size() == server_alias_secret.size() && !responder_secret.empty()) {
        CASE_EXPECT_EQ(0, memcmp(responder_secret.data(), server_alias_secret.data(), responder_secret.size()));
      }

      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                     server_dh.read_public(ct_second.data(), ct_second.size()));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, server_dh.calc_secret(server_secret));
      CASE_EXPECT_EQ(client_secret.size(), server_secret.size());
      if (client_secret.size() == server_secret.size() && !client_secret.empty()) {
        CASE_EXPECT_EQ(0, memcmp(client_secret.data(), server_secret.data(), server_secret.size()));
      }

      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, server_dh.close());
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, client_dh.close());
    }
  }
}

#endif
