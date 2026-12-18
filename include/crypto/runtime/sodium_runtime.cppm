module;

#include <sodium.h>

/**
 * @brief Injected service wrapping the libsodium primitives used by the crypto module.
 *
 * All operations are runtime instance methods so the application controls initialization and
 * dependency lifetimes explicitly. `SodiumRuntime` is move-disabled and copy-disabled; share it by
 * reference through the crypto services. libsodium operations used here are thread-safe after a
 * successful `sodium_init()`.
 *
 * Conventions:
 * - HMAC-SHA256 key length is 1..64 bytes; output is 32 bytes.
 * - HKDF-SHA256 outputs 1..(255 * 32) bytes.
 * - X25519 keys are 32 bytes; all-zero shared secrets and low-order failures are rejected.
 * - Ed25519 secret arguments are 32-byte seeds; signatures are 64 bytes.
 * - XChaCha20-Poly1305 AEAD uses 32-byte keys, 24-byte nonces, and 16-byte tags.
 * - Decryption/verify helpers return `false` on authentication/signature failure and zeroize
 *   any partial plaintext output.
 */
export module crypto:sodium_runtime;

import std;
import error;

export namespace crypto {

/** @brief Non-copyable libsodium runtime and primitive service. */
class SodiumRuntime
{
public:
    SodiumRuntime()
    {
        if (sodium_init() < 0) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::CryptoInitFailed,
                "libsodium initialization failed"
            };
        }
    }

    SodiumRuntime(const SodiumRuntime&) = delete;
    SodiumRuntime& operator=(const SodiumRuntime&) = delete;

    /**
     * @brief Fills `out` with cryptographically secure random bytes.
     * @param out destination buffer; empty span is a no-op.
     */
    void random_bytes(std::span<std::byte> out) const
    {
        if (out.empty()) {
            return;
        }
        randombytes_buf(out.data(), out.size());
    }

    /**
     * @brief Overwrites `out` with zeros using `sodium_memzero`.
     * @param out buffer to erase; empty span is a no-op.
     */
    void zeroize(std::span<std::byte> out) const noexcept
    {
        if (!out.empty()) {
            sodium_memzero(out.data(), out.size());
        }
    }

    /**
     * @brief Computes HMAC-SHA256.
     * @param key non-empty key up to 64 bytes; crypto chain keys are 32 bytes.
     * @param data arbitrary message bytes.
     * @param out destination for the 32-byte MAC.
     * @throws CryptoError on invalid sizes or libsodium failure.
     */
    void hmac_sha256(
        std::span<const std::byte> key,
        std::span<const std::byte> data,
        std::span<std::byte> out
    ) const
    {
        if (key.empty() || key.size() > 64 || out.size() != 32) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidArgument,
                "hmac-sha256 requires a non-empty key up to 64 bytes and a 32-byte output"
            };
        }
        const auto* key_ptr = reinterpret_cast<const unsigned char*>(key.data());
        const auto* data_ptr = data.empty()
            ? reinterpret_cast<const unsigned char*>("")
            : reinterpret_cast<const unsigned char*>(data.data());

        crypto_auth_hmacsha256_state state{};
        if (crypto_auth_hmacsha256_init(&state, key_ptr, key.size()) != 0) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InternalError,
                "hmac-sha256 init failed"
            };
        }
        if (crypto_auth_hmacsha256_update(&state, data_ptr, data.size()) != 0) {
            sodium_memzero(&state, sizeof(state));
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InternalError,
                "hmac-sha256 update failed"
            };
        }
        if (crypto_auth_hmacsha256_final(&state, reinterpret_cast<unsigned char*>(out.data())) != 0) {
            sodium_memzero(&state, sizeof(state));
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InternalError,
                "hmac-sha256 final failed"
            };
        }
        sodium_memzero(&state, sizeof(state));
    }

    /**
     * @brief Runs HKDF-SHA256 extract and expand.
     * @param salt extract salt; empty salt uses libsodium's zero-salt behavior.
     * @param input_key input keying material.
     * @param info expand context bytes.
     * @param out output buffer; length must be 1..(255 * 32).
     * @throws CryptoError on invalid output size or libsodium failure.
     */
    void hkdf_sha256(
        std::span<const std::byte> salt,
        std::span<const std::byte> input_key,
        std::span<const std::byte> info,
        std::span<std::byte> out
    ) const
    {
        if (out.empty() || out.size() > 0xffU * 32U) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidArgument,
                "hkdf-sha256 output length is out of range"
            };
        }
        const auto* salt_ptr = salt.empty()
            ? nullptr
            : reinterpret_cast<const unsigned char*>(salt.data());
        const auto* ikm_ptr = input_key.empty()
            ? reinterpret_cast<const unsigned char*>("")
            : reinterpret_cast<const unsigned char*>(input_key.data());
        const char* info_ptr = info.empty()
            ? ""
            : reinterpret_cast<const char*>(info.data());

        unsigned char prk[crypto_kdf_hkdf_sha256_KEYBYTES]{};
        if (crypto_kdf_hkdf_sha256_extract(
                prk,
                salt_ptr,
                salt.size(),
                ikm_ptr,
                input_key.size()
            )
            != 0) {
            sodium_memzero(prk, sizeof(prk));
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InternalError,
                "hkdf-sha256 extract failed"
            };
        }
        if (crypto_kdf_hkdf_sha256_expand(
                reinterpret_cast<unsigned char*>(out.data()),
                out.size(),
                info_ptr,
                info.size(),
                prk
            )
            != 0) {
            sodium_memzero(prk, sizeof(prk));
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InternalError,
                "hkdf-sha256 expand failed"
            };
        }
        sodium_memzero(prk, sizeof(prk));
    }

    /**
     * @brief Derives an X25519 public key from a 32-byte secret scalar.
     * @param secret 32-byte scalar.
     * @param public_out 32-byte destination.
     * @throws CryptoError on invalid size or libsodium failure.
     */
    void x25519_base(
        std::span<const std::byte> secret,
        std::span<std::byte> public_out
    ) const
    {
        if (secret.size() != 32 || public_out.size() != 32) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidArgument,
                "x25519 base requires 32-byte keys"
            };
        }
        if (crypto_scalarmult_curve25519_base(
                reinterpret_cast<unsigned char*>(public_out.data()),
                reinterpret_cast<const unsigned char*>(secret.data())
            )
            != 0) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InternalError,
                "x25519 base failed"
            };
        }
    }

    /**
     * @brief Computes an X25519 shared secret.
     *
     * Rejects libsodium failures and all-zero outputs so low-order peer public keys cannot produce
     * a predictable shared secret.
     *
     * @param secret 32-byte local scalar.
     * @param public_key 32-byte peer public key.
     * @param out 32-byte shared-secret destination.
     * @throws CryptoError with `InvalidKey` on invalid peer key/all-zero result.
     */
    void x25519(
        std::span<const std::byte> secret,
        std::span<const std::byte> public_key,
        std::span<std::byte> out
    ) const
    {
        if (secret.size() != 32 || public_key.size() != 32 || out.size() != 32) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidArgument,
                "x25519 requires 32-byte keys"
            };
        }
        if (crypto_scalarmult_curve25519(
                reinterpret_cast<unsigned char*>(out.data()),
                reinterpret_cast<const unsigned char*>(secret.data()),
                reinterpret_cast<const unsigned char*>(public_key.data())
            )
            != 0) {
            zeroize(out);
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidKey,
                "x25519 rejected an invalid public key"
            };
        }
        bool all_zero = true;
        for (const std::byte value: out) {
            if (value != std::byte{0}) {
                all_zero = false;
                break;
            }
        }
        if (all_zero) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidKey,
                "x25519 produced an all-zero shared secret"
            };
        }
    }

    /**
     * @brief Derives the Ed25519 public key from a 32-byte Ed25519 seed.
     * @param secret 32-byte seed.
     * @param public_out 32-byte public-key destination.
     * @throws CryptoError on invalid size or derivation failure.
     */
    void ed25519_public_from_secret(
        std::span<const std::byte> secret,
        std::span<std::byte> public_out
    ) const
    {
        if (secret.size() != 32 || public_out.size() != 32) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidArgument,
                "ed25519 public derivation requires 32-byte seed and output"
            };
        }
        unsigned char public_key[crypto_sign_ed25519_PUBLICKEYBYTES]{};
        unsigned char secret_key[crypto_sign_ed25519_SECRETKEYBYTES]{};
        if (crypto_sign_ed25519_seed_keypair(
                public_key,
                secret_key,
                reinterpret_cast<const unsigned char*>(secret.data())
            )
            != 0) {
            sodium_memzero(secret_key, sizeof(secret_key));
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InternalError,
                "ed25519 keypair derivation failed"
            };
        }
        std::copy(
            reinterpret_cast<const std::byte*>(public_key),
            reinterpret_cast<const std::byte*>(public_key) + crypto_sign_ed25519_PUBLICKEYBYTES,
            public_out.begin()
        );
        sodium_memzero(secret_key, sizeof(secret_key));
    }

    /**
     * @brief Signs a message with Ed25519 detached signature.
     *
     * The seed is expanded into a temporary libsodium keypair inside this call; the temporary
     * secret expansion is zeroized before returning.
     *
     * @param secret 32-byte Ed25519 seed.
     * @param message message bytes to sign.
     * @param signature_out 64-byte signature destination.
     * @throws CryptoError on invalid size or signing failure.
     */
    void ed25519_sign(
        std::span<const std::byte> secret,
        std::span<const std::byte> message,
        std::span<std::byte> signature_out
    ) const
    {
        if (secret.size() != 32 || signature_out.size() != 64) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidArgument,
                "ed25519 signing requires 32-byte seed and 64-byte signature"
            };
        }
        unsigned char public_key[crypto_sign_ed25519_PUBLICKEYBYTES]{};
        unsigned char secret_key[crypto_sign_ed25519_SECRETKEYBYTES]{};
        if (crypto_sign_ed25519_seed_keypair(
                public_key,
                secret_key,
                reinterpret_cast<const unsigned char*>(secret.data())
            )
            != 0) {
            sodium_memzero(secret_key, sizeof(secret_key));
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InternalError,
                "ed25519 keypair derivation failed"
            };
        }
        const auto* message_ptr = message.empty()
            ? reinterpret_cast<const unsigned char*>("")
            : reinterpret_cast<const unsigned char*>(message.data());
        unsigned long long signature_len = 0;
        const int result = crypto_sign_ed25519_detached(
            reinterpret_cast<unsigned char*>(signature_out.data()),
            &signature_len,
            message_ptr,
            message.size(),
            secret_key
        );
        sodium_memzero(secret_key, sizeof(secret_key));
        sodium_memzero(public_key, sizeof(public_key));
        if (result != 0 || signature_len != 64) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InternalError,
                "ed25519 signing failed"
            };
        }
    }

    /**
     * @brief Verifies an Ed25519 detached signature.
     * @param public_key 32-byte Ed25519 public key.
     * @param message original message bytes.
     * @param signature 64-byte signature.
     * @return `true` iff the signature is valid; malformed sizes return `false`.
     */
    [[nodiscard]] bool ed25519_verify(
        std::span<const std::byte> public_key,
        std::span<const std::byte> message,
        std::span<const std::byte> signature
    ) const noexcept
    {
        if (public_key.size() != 32 || signature.size() != 64) {
            return false;
        }
        const auto* message_ptr = message.empty()
            ? reinterpret_cast<const unsigned char*>("")
            : reinterpret_cast<const unsigned char*>(message.data());
        return crypto_sign_ed25519_verify_detached(
                   reinterpret_cast<const unsigned char*>(signature.data()),
                   message_ptr,
                   message.size(),
                   reinterpret_cast<const unsigned char*>(public_key.data())
               )
            == 0;
    }

    /**
     * @brief Converts an Ed25519 public key to its X25519 public key.
     * @param ed_public 32-byte Ed25519 public key.
     * @param x_public_out 32-byte X25519 destination.
     * @throws CryptoError with `InvalidKey` if the point cannot be converted.
     */
    void ed25519_public_to_x25519(
        std::span<const std::byte> ed_public,
        std::span<std::byte> x_public_out
    ) const
    {
        if (ed_public.size() != 32 || x_public_out.size() != 32) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidArgument,
                "ed25519-to-x25519 conversion requires 32-byte keys"
            };
        }
        if (crypto_sign_ed25519_pk_to_curve25519(
                reinterpret_cast<unsigned char*>(x_public_out.data()),
                reinterpret_cast<const unsigned char*>(ed_public.data())
            )
            != 0) {
            zeroize(x_public_out);
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidKey,
                "invalid ed25519 public key for x25519 conversion"
            };
        }
    }

    /**
     * @brief Converts a 32-byte Ed25519 seed to its X25519 secret scalar.
     * @param ed_secret 32-byte Ed25519 seed.
     * @param x_secret_out 32-byte X25519 destination.
     * @throws CryptoError on conversion failure.
     */
    void ed25519_secret_to_x25519(
        std::span<const std::byte> ed_secret,
        std::span<std::byte> x_secret_out
    ) const
    {
        if (ed_secret.size() != 32 || x_secret_out.size() != 32) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidArgument,
                "ed25519-to-x25519 secret conversion requires 32-byte keys"
            };
        }
        unsigned char public_key[crypto_sign_ed25519_PUBLICKEYBYTES]{};
        unsigned char secret_key[crypto_sign_ed25519_SECRETKEYBYTES]{};
        if (crypto_sign_ed25519_seed_keypair(
                public_key,
                secret_key,
                reinterpret_cast<const unsigned char*>(ed_secret.data())
            )
            != 0) {
            sodium_memzero(secret_key, sizeof(secret_key));
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InternalError,
                "ed25519 keypair derivation failed"
            };
        }
        if (crypto_sign_ed25519_sk_to_curve25519(
                reinterpret_cast<unsigned char*>(x_secret_out.data()),
                secret_key
            )
            != 0) {
            sodium_memzero(secret_key, sizeof(secret_key));
            zeroize(x_secret_out);
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidKey,
                "ed25519 secret conversion failed"
            };
        }
        sodium_memzero(secret_key, sizeof(secret_key));
        sodium_memzero(public_key, sizeof(public_key));
    }

    /**
     * @brief Encrypts and authenticates with XChaCha20-Poly1305 IETF.
     * @param key 32-byte message key.
     * @param nonce 24-byte unique nonce.
     * @param associated_data authenticated-but-unencrypted data.
     * @param plaintext plaintext bytes; may be empty.
     * @param ciphertext_out destination of exactly `plaintext.size() + 16` bytes (tag appended).
     * @throws CryptoError on invalid sizes or libsodium failure.
     */
    void aead_encrypt(
        std::span<const std::byte> key,
        std::span<const std::byte> nonce,
        std::span<const std::byte> associated_data,
        std::span<const std::byte> plaintext,
        std::span<std::byte> ciphertext_out
    ) const
    {
        if (key.size() != 32 || nonce.size() != 24
            || ciphertext_out.size() != plaintext.size() + 16) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidArgument,
                "aead encryption arguments have invalid sizes"
            };
        }
        const auto* ad_ptr = associated_data.empty()
            ? nullptr
            : reinterpret_cast<const unsigned char*>(associated_data.data());
        const unsigned char empty_plaintext = 0;
        const auto* plaintext_ptr = plaintext.empty()
            ? &empty_plaintext
            : reinterpret_cast<const unsigned char*>(plaintext.data());
        unsigned long long ciphertext_len = 0;
        const int result = crypto_aead_xchacha20poly1305_ietf_encrypt(
            reinterpret_cast<unsigned char*>(ciphertext_out.data()),
            &ciphertext_len,
            plaintext_ptr,
            plaintext.size(),
            ad_ptr,
            associated_data.size(),
            nullptr,
            reinterpret_cast<const unsigned char*>(nonce.data()),
            reinterpret_cast<const unsigned char*>(key.data())
        );
        if (result != 0 || ciphertext_len != ciphertext_out.size()) {
            zeroize(ciphertext_out);
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InternalError,
                "aead encryption failed"
            };
        }
    }

    /**
     * @brief Verifies and decrypts an XChaCha20-Poly1305 IETF ciphertext.
     *
     * Authentication failure clears any partially written plaintext buffer.
     *
     * @param key 32-byte message key.
     * @param nonce 24-byte nonce from the message.
     * @param associated_data authenticated data matching encryption input.
     * @param ciphertext ciphertext with trailing 16-byte tag.
     * @param plaintext_out destination of exactly `ciphertext.size() - 16` bytes.
     * @return `true` on successful authentication/decryption, `false` otherwise.
     */
    [[nodiscard]] bool aead_decrypt(
        std::span<const std::byte> key,
        std::span<const std::byte> nonce,
        std::span<const std::byte> associated_data,
        std::span<const std::byte> ciphertext,
        std::span<std::byte> plaintext_out
    ) const noexcept
    {
        if (key.size() != 32 || nonce.size() != 24 || ciphertext.size() < 16) {
            return false;
        }
        if (plaintext_out.size() != ciphertext.size() - 16) {
            return false;
        }
        const auto* ad_ptr = associated_data.empty()
            ? nullptr
            : reinterpret_cast<const unsigned char*>(associated_data.data());
        unsigned char empty_plaintext = 0;
        auto* plaintext_ptr = plaintext_out.empty()
            ? &empty_plaintext
            : reinterpret_cast<unsigned char*>(plaintext_out.data());
        unsigned long long plaintext_len = 0;
        const int result = crypto_aead_xchacha20poly1305_ietf_decrypt(
            plaintext_ptr,
            &plaintext_len,
            nullptr,
            reinterpret_cast<const unsigned char*>(ciphertext.data()),
            ciphertext.size(),
            ad_ptr,
            associated_data.size(),
            reinterpret_cast<const unsigned char*>(nonce.data()),
            reinterpret_cast<const unsigned char*>(key.data())
        );
        if (result != 0 || plaintext_len != plaintext_out.size()) {
            if (!plaintext_out.empty()) {
                sodium_memzero(plaintext_out.data(), plaintext_out.size());
            }
            return false;
        }
        return true;
    }

    /**
     * @brief Compares two byte spans without data-dependent early exit.
     * @param left first span.
     * @param right second span.
     * @return `true` when sizes match and bytes are equal.
     */
    [[nodiscard]] bool constant_time_equal(
        std::span<const std::byte> left,
        std::span<const std::byte> right
    ) const noexcept
    {
        if (left.size() != right.size()) {
            return false;
        }
        if (left.empty()) {
            return true;
        }
        return sodium_memcmp(left.data(), right.data(), left.size()) == 0;
    }
};

} // namespace crypto
