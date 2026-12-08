// Copyright 2026 atframework

#ifndef OPENSSL_SUPPRESS_DEPRECATED
#  define OPENSSL_SUPPRESS_DEPRECATED
#endif

#include <algorithm/base64.h>
#include <algorithm/compression.h>
#include <algorithm/crc.h>
#include <algorithm/crypto_cipher.h>
#include <algorithm/crypto_dh.h>
#include <algorithm/crypto_hmac.h>
#include <algorithm/murmur_hash.h>
#include <algorithm/sha.h>
#include <algorithm/xxtea.h>
#include <common/file_system.h>
#include <random/random_generator.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "frame/test_macros.h"

namespace {

static std::vector<unsigned char> make_pseudo_random_bytes(atfw::util::random::xoshiro256_starstar &rng, size_t len) {
  std::vector<unsigned char> out(len, 0);
  for (size_t i = 0; i < len; ++i) {
    out[i] = static_cast<unsigned char>(rng.random() & 0xFFu);
  }
  return out;
}

#if defined(ATFW_UTIL_MACRO_CRYPTO_CIPHER_ENABLED) &&                                                   \
    (defined(ATFRAMEWORK_UTILS_CRYPTO_USE_OPENSSL) || defined(ATFRAMEWORK_UTILS_CRYPTO_USE_LIBRESSL) || \
     defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL))
struct stress_crypto_global_guard {
  stress_crypto_global_guard() { atfw::util::crypto::cipher::init_global_algorithm(); }
  ~stress_crypto_global_guard() { atfw::util::crypto::cipher::cleanup_global_algorithm(); }
};

static void ensure_stress_crypto_inited() {
  static std::shared_ptr<stress_crypto_global_guard> guard = std::make_shared<stress_crypto_global_guard>();
  (void)guard;
}
#else
static void ensure_stress_crypto_inited() {}
#endif

}  // namespace

#ifdef CRYPTO_DH_ENABLED
CASE_TEST(stress_algorithm, crypto_dh_ecdh_and_kem_churn_and_fuzz) {
  ensure_stress_crypto_inited();

  atfw::util::random::xoshiro256_starstar rng;
  rng.init_seed(0xA1B2C3D4E5F60718ULL);

  const std::vector<std::string> &all_names = atfw::util::crypto::dh::get_all_curve_names();
  size_t ecdh_exchanges = 0;
  size_t kem_exchanges = 0;

  // Exercise every advertised ECDH and KEM algorithm across repeated key exchanges, rekey, and close/reuse.
  for (size_t idx = 0; idx < all_names.size(); ++idx) {
    const std::string &alg_name = all_names[idx];
    const bool is_kem = (alg_name.size() > 4 && 0 == alg_name.compare(0, 4, "kem:"));
    const bool is_ecdh = (alg_name.size() > 5 && 0 == alg_name.compare(0, 5, "ecdh:"));
    if (!is_kem && !is_ecdh) {
      continue;
    }

    atfw::util::crypto::dh::shared_context::ptr_t svr_shctx = atfw::util::crypto::dh::shared_context::create();
    atfw::util::crypto::dh::shared_context::ptr_t cli_shctx = atfw::util::crypto::dh::shared_context::create();
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_shctx->init(alg_name));
    CASE_EXPECT_EQ(
        atfw::util::crypto::dh::error_code_t::kOk,
        cli_shctx->init(is_kem ? atfw::util::crypto::dh::method_t::kKem : atfw::util::crypto::dh::method_t::kEcdh));

    atfw::util::crypto::dh svr_dh;
    atfw::util::crypto::dh cli_dh;
    const int rounds = is_kem ? 12 : 8;
    for (int round = 0; round < rounds; ++round) {
      if (0 == round || (round % 3) == 0) {
        if (round > 0) {
          CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh.close());
          CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, cli_dh.close());
        }
        CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh.init(svr_shctx));
        CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, cli_dh.init(cli_shctx));
      }

      std::vector<unsigned char> switch_params;
      std::vector<unsigned char> switch_public;
      atfw::util::crypto::dh::secret_buffer cli_secret;
      atfw::util::crypto::dh::secret_buffer svr_secret;

      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh.make_params(switch_params));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                     cli_dh.read_params(switch_params.data(), switch_params.size()));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, cli_dh.make_public(switch_public));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, cli_dh.calc_secret(cli_secret));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                     svr_dh.read_public(switch_public.data(), switch_public.size()));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh.calc_secret(svr_secret));

      CASE_EXPECT_FALSE(cli_secret.empty());
      CASE_EXPECT_EQ(cli_secret.size(), svr_secret.size());
      if (cli_secret.size() == svr_secret.size() && !cli_secret.empty()) {
        CASE_EXPECT_EQ(0, std::memcmp(cli_secret.data(), svr_secret.data(), svr_secret.size()));
      }

      if (is_kem) {
        ++kem_exchanges;
      } else {
        ++ecdh_exchanges;
      }
    }

    // Mutated / truncated / oversized peer parameters and public payloads must never crash or leak.
    for (int fuzz_i = 0; fuzz_i < 24; ++fuzz_i) {
      size_t fuzz_len = static_cast<size_t>(rng.random() % 2048u);
      std::vector<unsigned char> junk = make_pseudo_random_bytes(rng, fuzz_len);
      atfw::util::crypto::dh fuzz_cli;
      atfw::util::crypto::dh::shared_context::ptr_t fuzz_cli_ctx = atfw::util::crypto::dh::shared_context::create();
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                     fuzz_cli_ctx->init(is_kem ? atfw::util::crypto::dh::method_t::kKem
                                               : atfw::util::crypto::dh::method_t::kEcdh));
      CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, fuzz_cli.init(fuzz_cli_ctx));
      (void)fuzz_cli.read_params(junk.empty() ? nullptr : junk.data(), junk.size());

      if (fuzz_len > 0) {
        (void)svr_dh.read_public(junk.data(), junk.size());
      }
    }

    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh.close());
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, cli_dh.close());
  }

  CASE_EXPECT_GT(ecdh_exchanges, 0u);

#  if !defined(ATFRAMEWORK_UTILS_CRYPTO_USE_BORINGSSL)
  // Classic DH high-iteration handshake + invalid PEM cleanup stress.
  std::string pem_path;
  CASE_EXPECT_TRUE(atfw::util::file_system::dirname(__FILE__, 0, pem_path, 2));
  pem_path += atfw::util::file_system::DIRECTORY_SEPARATOR;
  pem_path += "resource";
  pem_path += atfw::util::file_system::DIRECTORY_SEPARATOR;
  pem_path += "test-dhparam.pem";

  for (int i = 0; i < 16; ++i) {
    atfw::util::crypto::dh::shared_context::ptr_t bad_ctx = atfw::util::crypto::dh::shared_context::create();
    CASE_EXPECT_NE(atfw::util::crypto::dh::error_code_t::kOk, bad_ctx->init(__FILE__));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::method_t::kInvalid, bad_ctx->get_method());

    atfw::util::crypto::dh::shared_context::ptr_t svr_shctx = atfw::util::crypto::dh::shared_context::create();
    atfw::util::crypto::dh::shared_context::ptr_t cli_shctx = atfw::util::crypto::dh::shared_context::create();
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_shctx->init(pem_path));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, cli_shctx->init(atfw::util::crypto::dh::method_t::kDh));

    atfw::util::crypto::dh svr_dh;
    atfw::util::crypto::dh cli_dh;
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh.init(svr_shctx));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, cli_dh.init(cli_shctx));

    std::vector<unsigned char> switch_params;
    std::vector<unsigned char> switch_public;
    std::vector<unsigned char> cli_secret;
    std::vector<unsigned char> svr_secret;
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh.make_params(switch_params));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                   cli_dh.read_params(switch_params.data(), switch_params.size()));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, cli_dh.make_public(switch_public));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, cli_dh.calc_secret(cli_secret));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk,
                   svr_dh.read_public(switch_public.data(), switch_public.size()));
    CASE_EXPECT_EQ(atfw::util::crypto::dh::error_code_t::kOk, svr_dh.calc_secret(svr_secret));
    CASE_EXPECT_EQ(cli_secret.size(), svr_secret.size());
    if (cli_secret.size() == svr_secret.size()) {
      CASE_EXPECT_EQ(0, std::memcmp(cli_secret.data(), svr_secret.data(), svr_secret.size()));
    }
  }
#  endif

  CASE_MSG_INFO() << "stress_algorithm DH/ECDH/KEM completed: ecdh=" << ecdh_exchanges << ", kem=" << kem_exchanges
                  << std::endl;
}
#endif

#ifdef ATFW_UTIL_MACRO_CRYPTO_CIPHER_ENABLED
CASE_TEST(stress_algorithm, crypto_cipher_roundtrip_and_tamper_stress) {
  ensure_stress_crypto_inited();

  atfw::util::random::xoshiro256_starstar rng;
  rng.init_seed(0xC10E2026CAFEBABEULL);

  const std::vector<std::string> &ciphers = atfw::util::crypto::cipher::get_all_cipher_names();
  CASE_EXPECT_GT(ciphers.size(), 0u);

  const size_t payload_sizes[] = {16u, 32u, 64u, 256u, 1024u, 4096u, 8192u};
  size_t total_ops = 0;

  for (size_t cidx = 0; cidx < ciphers.size(); ++cidx) {
    const std::string &cipher_name = ciphers[cidx];
    atfw::util::crypto::cipher enc;
    atfw::util::crypto::cipher dec;
    if (0 != enc.init(cipher_name, static_cast<int32_t>(atfw::util::crypto::cipher::mode_t::kEncrypt)) ||
        0 != dec.init(cipher_name, static_cast<int32_t>(atfw::util::crypto::cipher::mode_t::kDecrypt))) {
      continue;
    }

    const uint32_t key_bits = enc.get_key_bits();
    const size_t key_bytes = static_cast<size_t>((key_bits + 7u) / 8u);
    const size_t iv_bytes = static_cast<size_t>(enc.get_iv_size());
    const size_t block_bytes = static_cast<size_t>(enc.get_block_size());
    const size_t tag_bytes = static_cast<size_t>(enc.get_tag_size());
    const bool is_aead = enc.is_aead();

    std::vector<unsigned char> key = make_pseudo_random_bytes(rng, key_bytes > 0 ? key_bytes : 16u);
    CASE_EXPECT_EQ(0, enc.set_key(key.data(), key_bits));
    CASE_EXPECT_EQ(0, dec.set_key(key.data(), key_bits));

    for (size_t sidx = 0; sidx < sizeof(payload_sizes) / sizeof(payload_sizes[0]); ++sidx) {
      size_t plain_len = payload_sizes[sidx];
      if (!is_aead && block_bytes > 1u) {
        plain_len = ((plain_len + block_bytes - 1u) / block_bytes) * block_bytes;
      }

      std::vector<unsigned char> iv = make_pseudo_random_bytes(rng, iv_bytes);
      if (iv_bytes > 0) {
        CASE_EXPECT_EQ(0, enc.set_iv(iv.data(), iv.size()));
        CASE_EXPECT_EQ(0, dec.set_iv(iv.data(), iv.size()));
      }

      std::vector<unsigned char> plain = make_pseudo_random_bytes(rng, plain_len);
      std::vector<unsigned char> cipher_buf(plain_len + block_bytes + tag_bytes + 64u, 0);
      std::vector<unsigned char> recovered(plain_len + block_bytes + tag_bytes + 64u, 0);
      size_t cipher_len = cipher_buf.size();
      size_t recovered_len = recovered.size();

      if (is_aead) {
        std::vector<unsigned char> aad = make_pseudo_random_bytes(rng, 17u + (sidx * 13u));
        CASE_EXPECT_EQ(
            0, enc.encrypt_aead(plain.data(), plain.size(), cipher_buf.data(), &cipher_len, aad.data(), aad.size()));
        CASE_EXPECT_EQ(0, dec.decrypt_aead(cipher_buf.data(), cipher_len, recovered.data(), &recovered_len, aad.data(),
                                           aad.size()));
        CASE_EXPECT_EQ(plain.size(), recovered_len);
        if (plain.size() == recovered_len) {
          CASE_EXPECT_EQ(0, std::memcmp(plain.data(), recovered.data(), plain.size()));
        }

        // Tamper one bit of ciphertext/tag and verify AEAD rejects it cleanly.
        if (cipher_len > 0) {
          if (iv_bytes > 0) {
            CASE_EXPECT_EQ(0, dec.set_iv(iv.data(), iv.size()));
          }
          cipher_buf[cipher_len - 1u] ^= 0x01u;
          size_t tamper_out_len = recovered.size();
          CASE_EXPECT_NE(0, dec.decrypt_aead(cipher_buf.data(), cipher_len, recovered.data(), &tamper_out_len,
                                             aad.data(), aad.size()));
        }
      } else {
        CASE_EXPECT_EQ(0, enc.encrypt(plain.data(), plain.size(), cipher_buf.data(), &cipher_len));
        CASE_EXPECT_EQ(0, dec.decrypt(cipher_buf.data(), cipher_len, recovered.data(), &recovered_len));
        CASE_EXPECT_EQ(plain.size(), recovered_len);
        if (plain.size() == recovered_len) {
          CASE_EXPECT_EQ(0, std::memcmp(plain.data(), recovered.data(), plain.size()));
        }
      }
      ++total_ops;
    }

    CASE_EXPECT_EQ(0, enc.close());
    CASE_EXPECT_EQ(0, dec.close());
  }

  CASE_EXPECT_GT(total_ops, 0u);
  CASE_MSG_INFO() << "stress_algorithm crypto_cipher completed: " << total_ops << " cipher operations." << std::endl;
}
#endif

#ifdef ATFW_UTIL_MACRO_CRYPTO_HMAC_ENABLED
CASE_TEST(stress_algorithm, crypto_hmac_and_hkdf_stress) {
  ensure_stress_crypto_inited();

  atfw::util::random::xoshiro256_starstar rng;
  rng.init_seed(0x484D4143484B4446ULL);

  const atfw::util::crypto::digest_type_t digests[] = {
      atfw::util::crypto::digest_type_t::kSha1,   atfw::util::crypto::digest_type_t::kSha224,
      atfw::util::crypto::digest_type_t::kSha256, atfw::util::crypto::digest_type_t::kSha384,
      atfw::util::crypto::digest_type_t::kSha512,
  };

  for (size_t d = 0; d < sizeof(digests) / sizeof(digests[0]); ++d) {
    const atfw::util::crypto::digest_type_t digest = digests[d];
    const size_t hash_len = atfw::util::crypto::get_digest_output_length(digest);
    CASE_EXPECT_GT(hash_len, 0u);

    for (int iter = 0; iter < 64; ++iter) {
      std::vector<unsigned char> key = make_pseudo_random_bytes(rng, 1u + static_cast<size_t>(rng.random() % 130u));
      std::vector<unsigned char> msg = make_pseudo_random_bytes(rng, static_cast<size_t>(rng.random() % 4097u));

      std::vector<unsigned char> one_shot =
          atfw::util::crypto::hmac::compute_to_binary(digest, key.data(), key.size(), msg.data(), msg.size());
      CASE_EXPECT_EQ(hash_len, one_shot.size());

      atfw::util::crypto::hmac stream_hmac;
      CASE_EXPECT_EQ(atfw::util::crypto::hmac_error_code_t::kOk, stream_hmac.init(digest, key.data(), key.size()));
      size_t offset = 0;
      while (offset < msg.size()) {
        size_t chunk = 1u + static_cast<size_t>(rng.random() % 257u);
        if (chunk > msg.size() - offset) {
          chunk = msg.size() - offset;
        }
        CASE_EXPECT_EQ(atfw::util::crypto::hmac_error_code_t::kOk, stream_hmac.update(msg.data() + offset, chunk));
        offset += chunk;
      }

      std::vector<unsigned char> stream_out(hash_len, 0);
      size_t stream_out_len = stream_out.size();
      CASE_EXPECT_EQ(atfw::util::crypto::hmac_error_code_t::kOk, stream_hmac.final(stream_out.data(), &stream_out_len));
      CASE_EXPECT_EQ(hash_len, stream_out_len);
      CASE_EXPECT_EQ(0, std::memcmp(one_shot.data(), stream_out.data(), hash_len));
      CASE_EXPECT_EQ(atfw::util::crypto::hmac_error_code_t::kOk, stream_hmac.close());

      // HKDF extract + expand must equal one-shot derive.
      std::vector<unsigned char> salt = make_pseudo_random_bytes(rng, static_cast<size_t>(rng.random() % 64u));
      std::vector<unsigned char> info = make_pseudo_random_bytes(rng, static_cast<size_t>(rng.random() % 64u));
      const size_t okm_len = 1u + static_cast<size_t>(rng.random() % 256u);

      std::vector<unsigned char> prk(hash_len, 0);
      size_t prk_len = prk.size();
      CASE_EXPECT_EQ(atfw::util::crypto::hkdf::error_code_t::kOk,
                     atfw::util::crypto::hkdf::extract(digest, salt.empty() ? nullptr : salt.data(), salt.size(),
                                                       key.data(), key.size(), prk.data(), &prk_len));
      CASE_EXPECT_EQ(hash_len, prk_len);

      std::vector<unsigned char> okm_split(okm_len, 0);
      CASE_EXPECT_EQ(atfw::util::crypto::hkdf::error_code_t::kOk,
                     atfw::util::crypto::hkdf::expand(digest, prk.data(), prk_len, info.empty() ? nullptr : info.data(),
                                                      info.size(), okm_split.data(), okm_split.size()));

      std::vector<unsigned char> okm_direct = atfw::util::crypto::hkdf::derive_to_binary(
          digest, gsl::make_span(salt), gsl::make_span(key), gsl::make_span(info), okm_len);
      CASE_EXPECT_EQ(okm_len, okm_direct.size());
      if (okm_len == okm_direct.size()) {
        CASE_EXPECT_EQ(0, std::memcmp(okm_split.data(), okm_direct.data(), okm_len));
      }
    }
  }
}
#endif

#ifdef ATFW_UTIL_MACRO_COMPRESSION_ENABLED
CASE_TEST(stress_algorithm, compression_roundtrip_and_corrupt_fuzz) {
  atfw::util::random::xoshiro256_starstar rng;
  rng.init_seed(0xC0995E552026ULL);

  std::vector<atfw::util::compression::algorithm_t> algorithms;
#  if defined(ATFW_UTIL_MACRO_COMPRESSION_ZSTD)
  algorithms.push_back(atfw::util::compression::algorithm_t::kZstd);
#  endif
#  if defined(ATFW_UTIL_MACRO_COMPRESSION_LZ4)
  algorithms.push_back(atfw::util::compression::algorithm_t::kLz4);
#  endif
#  if defined(ATFW_UTIL_MACRO_COMPRESSION_SNAPPY)
  algorithms.push_back(atfw::util::compression::algorithm_t::kSnappy);
#  endif
#  if defined(ATFW_UTIL_MACRO_COMPRESSION_ZLIB)
  algorithms.push_back(atfw::util::compression::algorithm_t::kZlib);
#  endif

  const atfw::util::compression::level_t levels[] = {
      atfw::util::compression::level_t::kFast,
      atfw::util::compression::level_t::kBalanced,
      atfw::util::compression::level_t::kHighRatio,
  };

  // Construct 4 distinct payload distributions: tiny (1B), repetitive, pseudo-random, large structured.
  std::vector<std::vector<unsigned char> > payloads;
  payloads.push_back(std::vector<unsigned char>(1u, static_cast<unsigned char>('Z')));
  payloads.push_back(std::vector<unsigned char>(16384u, static_cast<unsigned char>('A')));
  payloads.push_back(make_pseudo_random_bytes(rng, 12289u));
  {
    std::vector<unsigned char> structured;
    structured.reserve(131072u);
    const std::string chunk = "atframe_utils-stress-compression-block-0123456789-abcdef\n";
    while (structured.size() < 131072u) {
      structured.insert(structured.end(), chunk.begin(), chunk.end());
      structured.push_back(static_cast<unsigned char>(rng.random() & 0xFFu));
    }
    payloads.push_back(std::move(structured));
  }

  for (size_t a = 0; a < algorithms.size(); ++a) {
    for (size_t l = 0; l < sizeof(levels) / sizeof(levels[0]); ++l) {
      for (size_t p = 0; p < payloads.size(); ++p) {
        const std::vector<unsigned char> &input = payloads[p];
        std::vector<unsigned char> compressed;
        std::vector<unsigned char> decompressed;
        int ret = atfw::util::compression::compress(algorithms[a], gsl::make_span(input), compressed, levels[l]);
        CASE_EXPECT_EQ(atfw::util::compression::error_code_t::kOk, ret);
        ret =
            atfw::util::compression::decompress(algorithms[a], gsl::make_span(compressed), input.size(), decompressed);
        CASE_EXPECT_EQ(atfw::util::compression::error_code_t::kOk, ret);
        CASE_EXPECT_EQ(input.size(), decompressed.size());
        if (input.size() == decompressed.size() && !input.empty()) {
          CASE_EXPECT_EQ(0, std::memcmp(input.data(), decompressed.data(), input.size()));
        }
      }
    }

    // Corrupted / truncated compressed buffers must fail gracefully without OOB or leak.
    for (int f = 0; f < 64; ++f) {
      size_t junk_len = 1u + static_cast<size_t>(rng.random() % 512u);
      std::vector<unsigned char> junk = make_pseudo_random_bytes(rng, junk_len);
      std::vector<unsigned char> out;
      (void)atfw::util::compression::decompress(algorithms[a], gsl::make_span(junk), 4096u, out);
    }
  }
}
#endif

CASE_TEST(stress_algorithm, hash_base64_and_xxtea_stress) {
  atfw::util::random::xoshiro256_starstar rng;
  rng.init_seed(0xB45E64AA11223344ULL);

  const atfw::util::base64_mode_t::type modes[] = {
      atfw::util::base64_mode_t::EN_BMT_STANDARD,
      atfw::util::base64_mode_t::EN_BMT_UTF7,
      atfw::util::base64_mode_t::EN_BMT_IMAP_MAILBOX_NAME,
      atfw::util::base64_mode_t::EN_BMT_URL_FILENAME_SAFE,
  };

  for (int i = 0; i < 256; ++i) {
    const size_t len = static_cast<size_t>(rng.random() % 1025u);
    std::vector<unsigned char> raw = make_pseudo_random_bytes(rng, len);
    const unsigned char *raw_ptr = raw.empty() ? reinterpret_cast<const unsigned char *>("") : raw.data();

    // Base64 roundtrip across all 4 modes.
    for (size_t m = 0; m < sizeof(modes) / sizeof(modes[0]); ++m) {
      std::string encoded;
      std::string decoded;
      CASE_EXPECT_EQ(0, atfw::util::base64_encode(encoded, raw_ptr, raw.size(), modes[m]));
      CASE_EXPECT_EQ(0, atfw::util::base64_decode(decoded, reinterpret_cast<const unsigned char *>(encoded.data()),
                                                  encoded.size(), modes[m]));
      CASE_EXPECT_EQ(raw.size(), decoded.size());
      if (!raw.empty() && raw.size() == decoded.size()) {
        CASE_EXPECT_EQ(0, std::memcmp(raw.data(), decoded.data(), raw.size()));
      }
    }

    // Malformed Base64 fuzz must not crash or leak.
    std::string fuzz_decoded;
    (void)atfw::util::base64_decode(fuzz_decoded, raw_ptr, raw.size(), modes[static_cast<size_t>(i) % 4u]);

    // SHA streaming vs one-shot consistency.
    atfw::util::hash::sha sha256_ctx;
    CASE_EXPECT_TRUE(sha256_ctx.init(atfw::util::hash::sha::EN_ALGORITHM_SHA256));
    if (!raw.empty()) {
      size_t split = raw.size() / 2u;
      sha256_ctx.update(raw.data(), split);
      sha256_ctx.update(raw.data() + split, raw.size() - split);
    }
    sha256_ctx.final();
    std::string one_shot_sha =
        atfw::util::hash::sha::hash_to_hex(atfw::util::hash::sha::EN_ALGORITHM_SHA256, raw_ptr, raw.size());
    CASE_EXPECT_EQ(one_shot_sha, sha256_ctx.get_output_hex());

    // CRC incremental vs single-pass consistency.
    uint32_t c32_full = atfw::util::crc32(raw_ptr, raw.size(), 0xFFFFFFFFu);
    uint64_t c64_full = atfw::util::crc64(raw_ptr, raw.size(), 0xFFFFFFFFFFFFFFFFULL);
    if (!raw.empty()) {
      size_t split = raw.size() / 3u;
      uint32_t c32_part = atfw::util::crc32(raw.data(), split, 0xFFFFFFFFu);
      c32_part = atfw::util::crc32(raw.data() + split, raw.size() - split, c32_part);
      CASE_EXPECT_EQ(c32_full, c32_part);

      uint64_t c64_part = atfw::util::crc64(raw.data(), split, 0xFFFFFFFFFFFFFFFFULL);
      c64_part = atfw::util::crc64(raw.data() + split, raw.size() - split, c64_part);
      CASE_EXPECT_EQ(c64_full, c64_part);
    }

    // MurmurHash unaligned offset consistency.
    if (raw.size() >= 4u) {
      std::vector<unsigned char> shifted(raw.size() + 3u, 0);
      std::memcpy(shifted.data() + 3u, raw.data(), raw.size());
      const int ilen = static_cast<int>(raw.size());
      CASE_EXPECT_EQ(atfw::util::hash::murmur_hash2(raw.data(), ilen, 0x12345678u),
                     atfw::util::hash::murmur_hash2(shifted.data() + 3u, ilen, 0x12345678u));
      CASE_EXPECT_EQ(atfw::util::hash::murmur_hash2_64a(raw.data(), ilen, 0x123456789ABCDEF0ULL),
                     atfw::util::hash::murmur_hash2_64a(shifted.data() + 3u, ilen, 0x123456789ABCDEF0ULL));
      uint64_t h128_a[2] = {0, 0};
      uint64_t h128_b[2] = {0, 0};
      atfw::util::hash::murmur_hash3_x64_128(raw.data(), ilen, 42u, h128_a);
      atfw::util::hash::murmur_hash3_x64_128(shifted.data() + 3u, ilen, 42u, h128_b);
      CASE_EXPECT_EQ(h128_a[0], h128_b[0]);
      CASE_EXPECT_EQ(h128_a[1], h128_b[1]);
    }
  }

  // XXTEA roundtrip across many key & block-multiple sizes.
  for (int i = 0; i < 256; ++i) {
    std::vector<unsigned char> key_bytes = make_pseudo_random_bytes(rng, 16u);
    atfw::util::xxtea_key key;
    atfw::util::xxtea_setup(&key, key_bytes.data());

    const size_t data_len = (1u + static_cast<size_t>(rng.random() % 256u)) * 8u;
    std::vector<unsigned char> plain = make_pseudo_random_bytes(rng, data_len);
    std::vector<unsigned char> work = plain;
    atfw::util::xxtea_encrypt(&key, work.data(), work.size());
    atfw::util::xxtea_decrypt(&key, work.data(), work.size());
    CASE_EXPECT_EQ(0, std::memcmp(plain.data(), work.data(), plain.size()));
  }
}
