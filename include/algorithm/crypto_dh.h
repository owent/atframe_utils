// Copyright 2026 atframework
//
// Create by owent on 2017.09.19

#ifndef UTIL_ALGORITHM_CRYPTO_DH_H
#define UTIL_ALGORITHM_CRYPTO_DH_H

#pragma once

// ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL, ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL,ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL,
// ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS

#include <config/atframe_utils_build_feature.h>

#include <nostd/string_view.h>

#if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
    defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_MBEDTLS)
#  define CRYPTO_DH_ENABLED 1
#endif

#ifdef CRYPTO_DH_ENABLED

#  include <cstdint>
#  include <memory>
#  include <string>
#  include <vector>

#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
// Forward declarations for OpenSSL/LibreSSL/BoringSSL types used in private helpers.
// Declaring these here lets us avoid pulling <openssl/bn.h> into the public header.
extern "C" {
struct bignum_st;
}
#  endif

ATFRAMEWORK_UTILS_NAMESPACE_BEGIN
namespace crypto {

/**
 * @brief DH, ECDH and post-quantum / hybrid KEM (ML-KEM) key exchange progress
 * @note TLS handshake (framed params):
 *         server process: shared_context::init(algorithm name)->make_params->read_public->calc_secret
 *         client process: shared_context::init(method_t::kDh/kEcdh/kKem)->read_params->make_public->calc_secret
 * @note Static configure (ECDH):
 *         server1 process: shared_context::init(curve name)->make_params->make_public->read_public->calc_secret
 *         server2 process: shared_context::init(curve name)->make_params->make_public->read_public->calc_secret
 * @note Static configure (KEM / Hybrid KEM, raw FIPS 203 & TLS 1.3 hybrid encoding):
 *         initiator process: shared_context::init("kem:<name>")->make_params->make_public->calc_secret(ss, ct, ct_len)
 *                            (or read_public(ct, ct_len)->calc_secret(ss))
 *         responder process: shared_context::init("kem:<name>")->read_public(ek, ek_len, &ct)->calc_secret(ss)
 */
class dh {
 public:
  enum class method_t : int32_t {
    kInvalid = 0,  // inner
    kDh = 1,       // dh algorithm
    kEcdh = 2,     // ecdh algorithm
    kKem = 3,      // post-quantum / hybrid KEM algorithm (e.g. ML-KEM-512/768/1024, X25519MLKEM768)
  };

  enum class error_code_t : int32_t {
    kOk = 0,
    kInvalidParam = -1,
    kNotInited = -2,
    kAlreadyInited = -3,
    kMalloc = -4,
    kDisabled = -11,
    kNotSupport = -12,
    kOperation = -13,
    kInitRandomEngine = -14,
    kNotClientMode = -15,
    kNotServerMode = -16,
    kAlgorithmMismatch = -17,
    kReadDhparamFile = -21,
    kInitDhparam = -22,
    kInitDhReadParam = -23,
    kInitDhGenerateKey = -24,
    kInitDhReadKey = -25,
    kInitDhGenerateSecret = -26,
  };

  // Comparison operators with int (legacy callers compare against 0). Allows
  // `dh.init(...) != 0`, `dh.init(...) < 0`, etc. without sprinkling
  // static_cast<int> at every call site.
  friend constexpr bool operator==(error_code_t lhs, int rhs) noexcept { return static_cast<int>(lhs) == rhs; }
  friend constexpr bool operator==(int lhs, error_code_t rhs) noexcept { return lhs == static_cast<int>(rhs); }
  friend constexpr bool operator!=(error_code_t lhs, int rhs) noexcept { return static_cast<int>(lhs) != rhs; }
  friend constexpr bool operator!=(int lhs, error_code_t rhs) noexcept { return lhs != static_cast<int>(rhs); }
  friend constexpr bool operator<(error_code_t lhs, int rhs) noexcept { return static_cast<int>(lhs) < rhs; }
  friend constexpr bool operator<(int lhs, error_code_t rhs) noexcept { return lhs < static_cast<int>(rhs); }
  friend constexpr bool operator<=(error_code_t lhs, int rhs) noexcept { return static_cast<int>(lhs) <= rhs; }
  friend constexpr bool operator<=(int lhs, error_code_t rhs) noexcept { return lhs <= static_cast<int>(rhs); }
  friend constexpr bool operator>(error_code_t lhs, int rhs) noexcept { return static_cast<int>(lhs) > rhs; }
  friend constexpr bool operator>(int lhs, error_code_t rhs) noexcept { return lhs > static_cast<int>(rhs); }
  friend constexpr bool operator>=(error_code_t lhs, int rhs) noexcept { return static_cast<int>(lhs) >= rhs; }
  friend constexpr bool operator>=(int lhs, error_code_t rhs) noexcept { return lhs >= static_cast<int>(rhs); }

  enum class flags_t : uint32_t {
    kNone = 0,
    kServerMode = 0x01,
    kClientMode = 0x02,
  };

  // Forward declarations: definitions live in crypto_dh.cpp so that this
  // public header does not depend on OpenSSL/mbedtls headers.
  struct dh_context_t;

  class shared_context {
   public:
    struct dh_param_t;
    struct random_engine_t;

    using ptr_t = std::shared_ptr<shared_context>;

   private:
    struct ATFRAMEWORK_UTILS_API creator_helper {};

    ATFRAMEWORK_UTILS_API shared_context();

   public:
    ATFRAMEWORK_UTILS_API explicit shared_context(creator_helper &helper);
    ATFRAMEWORK_UTILS_API ~shared_context();
    ATFRAMEWORK_UTILS_API static ptr_t create();

    /**
     * @brief initialize a shared context for server/static mode
     * @param name algorithm name: ecdh:[ECDH algorithm name], kem:[KEM algorithm name], or path of dh parameter PEM
     * file
     * @note using RFC 4492 for ECDH algorithm, FIPS 203 / TLS 1.3 hybrid groups for ML-KEM algorithms
     * @return error_code_t::kOk or error code
     */
    ATFRAMEWORK_UTILS_API error_code_t init(nostd::string_view name);

    /**
     * @brief initialize a shared context for client mode
     * @param method algorithm method
     * @return error_code_t::kOk or error code
     */
    ATFRAMEWORK_UTILS_API error_code_t init(method_t method);

    /**
     * @brief reset shared resource
     */
    ATFRAMEWORK_UTILS_API void reset();

    /**
     * @brief random buffer
     * @return error_code_t::kOk or error code
     */
    ATFRAMEWORK_UTILS_API error_code_t random(void *output, size_t output_sz);

    ATFRAMEWORK_UTILS_API bool is_client_mode() const;

    ATFRAMEWORK_UTILS_API method_t get_method() const;

   private:
    friend class dh;

    ATFRAMEWORK_UTILS_API const dh_param_t &get_dh_parameter() const;
    ATFRAMEWORK_UTILS_API const random_engine_t &get_random_engine() const;
    ATFRAMEWORK_UTILS_API random_engine_t &get_random_engine();

#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
    ATFRAMEWORK_UTILS_API error_code_t try_reset_ecp_id(int group_id);
    /**
     * @brief Try to reset DH Params of P,G
     *
     * @param DH_p INOUT new P
     * @param DH_g INOUT new G
     * @return error_code_t::kOk or error code
     * @note DH_p and DH_g will be set to nullptr when moved in, user must free them if they are still not nullptr
     */
    ATFRAMEWORK_UTILS_API error_code_t try_reset_dh_params(struct bignum_st *&DH_p, struct bignum_st *&DH_g);
#  endif

    uint32_t flags_;
    method_t method_;
    std::unique_ptr<dh_param_t> dh_param_;
    std::unique_ptr<random_engine_t> random_engine_;
  };

 public:
  ATFRAMEWORK_UTILS_API dh();
  ATFRAMEWORK_UTILS_API ~dh();

  /**
   * @brief initialize
   * @param shared_context shared context
   * @note Close this exchange before initializing it again.
   * @return error_code_t::kOk or error code
   */
  ATFRAMEWORK_UTILS_API error_code_t init(shared_context::ptr_t shared_context);

  /**
   * @brief release all resources
   * @return error_code_t::kOk or error code
   */
  ATFRAMEWORK_UTILS_API error_code_t close();

  /**
   * @brief set last error returned by crypto library
   * @param err error code returned by crypto library
   */
  ATFRAMEWORK_UTILS_API void set_last_errno(int e);

  /**
   * @brief get last error returned by crypto library
   * @return last error code returned by crypto library
   */
  ATFRAMEWORK_UTILS_API int get_last_errno() const;

  /**
   * @brief          Setup and write the ServerKeyExchange parameters
   *
   * @param param    destination buffer
   *
   * @note           This function assumes that ctx->P and ctx->G
   *                 have already been properly set
   *
   * @note           server process: make_params->read_public->calc_secret
   * @return         error_code_t::kOk if successful, or error code
   */
  ATFRAMEWORK_UTILS_API error_code_t make_params(std::vector<unsigned char> &param);

  /**
   * @brief          Parse the ServerKeyExchange parameters
   *
   * @param input    input buffer
   * @param ilen     size of buffer
   *
   * @note           client process: read_params->make_public->calc_secret
   * @return         error_code_t::kOk if successful, or error code
   */
  ATFRAMEWORK_UTILS_API error_code_t read_params(const unsigned char *input, size_t ilen);

  /**
   * @brief          Create own private value X and export G^X
   *
   * @param param    destination buffer
   *
   * @note           client process: read_params->make_public->calc_secret
   * @return         error_code_t::kOk if successful, or error code
   */
  ATFRAMEWORK_UTILS_API error_code_t make_public(std::vector<unsigned char> &param);

  /**
   * @brief          Import the peer's public value G^Y (DH/ECDH) or KEM public key / ciphertext
   *
   * @param input          input buffer (peer public key for DH/ECDH/KEM-encap, or ciphertext for KEM-decap)
   * @param ilen           size of input buffer
   * @param kem_ciphertext optional output buffer for KEM encapsulation ciphertext:
   *                       when non-null in method_t::kKem mode, input is treated as peer's raw encapsulation key (ek),
   *                       encapsulation is performed, the resulting raw ciphertext (ct) is written to *kem_ciphertext,
   *                       and the derived shared secret is retrieved via a subsequent calc_secret().
   *                       when null in method_t::kKem mode, input is treated as peer's raw ciphertext (ct) to be
   *                       decapsulated in calc_secret(). Ignored for DH/ECDH.
   *
   * @note           server process (DH/ECDH/TLS-KEM): make_params->read_public->calc_secret
   * @note           responder process (static KEM):   read_public(peer_ek, ek_len, &ct)->calc_secret(secret)
   * @return         error_code_t::kOk if successful, or error code
   */
  ATFRAMEWORK_UTILS_API error_code_t read_public(const unsigned char *input, size_t ilen,
                                                 std::vector<unsigned char> *kem_ciphertext = nullptr);

  /** Owns secret bytes and wipes them when replaced or destroyed. */
  class secret_buffer {
   public:
    secret_buffer() noexcept = default;
    ATFRAMEWORK_UTILS_API explicit secret_buffer(size_t size);
    ATFRAMEWORK_UTILS_API ~secret_buffer();

    secret_buffer(const secret_buffer &) = delete;
    secret_buffer &operator=(const secret_buffer &) = delete;
    ATFRAMEWORK_UTILS_API secret_buffer(secret_buffer &&other) noexcept;
    ATFRAMEWORK_UTILS_API secret_buffer &operator=(secret_buffer &&other) noexcept;

    ATFW_UTIL_FORCEINLINE unsigned char *data() noexcept { return bytes_.data(); }
    ATFW_UTIL_FORCEINLINE const unsigned char *data() const noexcept { return bytes_.data(); }
    ATFW_UTIL_FORCEINLINE size_t size() const noexcept { return bytes_.size(); }
    ATFW_UTIL_FORCEINLINE bool empty() const noexcept { return bytes_.empty(); }

   private:
    friend class dh;
    std::vector<unsigned char> bytes_;
  };

  /**
   * @brief          Derive and export the shared secret (G^Y)^X mod P or KEM shared secret
   *
   * @param output              destination buffer for derived shared secret
   * @param kem_ciphertext      optional input buffer for KEM ciphertext (ct) decapsulation in method_t::kKem mode:
   *                            when non-null, decapsulates directly using own private key generated by make_params().
   *                            when null, returns the encapsulated secret from read_public(..., &ct)/make_public()
   *                            or decapsulates the ciphertext previously supplied to read_public(ct, ct_len).
   *                            Ignored for DH/ECDH.
   * @param kem_ciphertext_size size of kem_ciphertext in bytes
   * @note Any previous output is wiped when replaced, including on a failed calculation.
   *
   * @return         error_code_t::kOk if successful, or error code
   *
   */
  ATFRAMEWORK_UTILS_API error_code_t calc_secret(secret_buffer &output, const unsigned char *kem_ciphertext = nullptr,
                                                 size_t kem_ciphertext_size = 0);

  /** Legacy output overload. Use secret_buffer for automatic wiping on destruction. */
  ATFRAMEWORK_UTILS_API error_code_t calc_secret(std::vector<unsigned char> &output,
                                                 const unsigned char *kem_ciphertext = nullptr,
                                                 size_t kem_ciphertext_size = 0);

 public:
  /**
   * @brief Get all supported KEM algorithm names ("kem:<name>") and ECDH curve names ("ecdh:<name>")
   *        in default preference order (hybrid ML-KEM, pure ML-KEM, then classical ECDH)
   */
  static ATFRAMEWORK_UTILS_API const std::vector<std::string> &get_all_curve_names();

 private:
#  if defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
      defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  error_code_t check_or_setup_ecp_id(int group_id);
  error_code_t check_or_setup_dh_pg_gy(struct bignum_st *&DH_p, struct bignum_st *&DH_g, struct bignum_st *&DH_gy);
#  endif

  int last_errorno_;
  shared_context::ptr_t shared_context_;
  std::unique_ptr<dh_context_t> dh_context_;
};
}  // namespace crypto
ATFRAMEWORK_UTILS_NAMESPACE_END

#endif

#endif
