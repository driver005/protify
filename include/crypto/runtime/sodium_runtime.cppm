module;

#include <sodium.h>

export module crypto:sodium_runtime;

import std;
import error;

export namespace crypto {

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

    void random_bytes(std::span<std::byte> out) const
    {
        if (out.empty()) {
            return;
        }
        randombytes_buf(out.data(), out.size());
    }

    void zeroize(std::span<std::byte> out) const noexcept
    {
        if (!out.empty()) {
            sodium_memzero(out.data(), out.size());
        }
    }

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
