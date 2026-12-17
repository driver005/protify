export module crypto:key_exchange;

import std;
import error;
import :identity_key_pair;
import :key_exchange_initiation;
import :key_exchange_initiator_output;
import :key_exchange_result;
import :key_store;
import :one_time_pre_key;
import :pre_key_bundle;
import :public_key;
import :secret_key;
import :secure_bytes;
import :signed_pre_key;
import :signed_pre_key_public;
import :sodium_runtime;
import :x25519_key_pair;

export namespace crypto {

class KeyExchange
{
public:
    KeyExchange(SodiumRuntime& runtime, KeyStore& keys) :
        m_runtime{runtime},
        m_keys{keys}
    {
    }

    [[nodiscard]] KeyExchangeInitiatorOutput initiate(
        const PreKeyBundle& remote
    ) const
    {
        auto local_identity = m_keys.get().identity();
        auto& runtime = m_runtime.get();

        const bool signature_valid = runtime.ed25519_verify(
            remote.identity_signing_key().span(),
            remote.signed_pre_key().key().span(),
            remote.signed_pre_key().signature().span()
        );
        if (!signature_valid) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidSignature,
                "signed prekey signature verification failed"
            };
        }

        std::array<std::byte, 32> remote_identity_dh_public{};
        runtime.ed25519_public_to_x25519(
            remote.identity_signing_key().span(),
            remote_identity_dh_public
        );
        X25519KeyPair ephemeral{runtime};
        std::vector<std::byte> input_key;
        input_key.reserve(
            remote.one_time_pre_key().has_value() ? 128U : 96U
        );

        append_dh(
            input_key,
            local_identity->dh_key_pair().secret_key().span(),
            remote.signed_pre_key().key().span()
        );
        append_dh(
            input_key,
            ephemeral.secret_key().span(),
            remote_identity_dh_public
        );
        append_dh(
            input_key,
            ephemeral.secret_key().span(),
            remote.signed_pre_key().key().span()
        );
        if (remote.one_time_pre_key().has_value()) {
            append_dh(
                input_key,
                ephemeral.secret_key().span(),
                remote.one_time_pre_key()->key().span()
            );
        }

        SecretKey shared_secret = derive_shared_secret(input_key);
        runtime.zeroize(input_key);
        runtime.zeroize(remote_identity_dh_public);

        const std::optional<std::uint32_t> one_time_pre_key_id =
            remote.one_time_pre_key().has_value()
                ? std::optional<std::uint32_t>{remote.one_time_pre_key()->id()}
                : std::nullopt;

        KeyExchangeInitiation initiation{
            local_identity->signing_public_key(),
            ephemeral.public_key(),
            remote.signed_pre_key().id(),
            one_time_pre_key_id
        };
        KeyExchangeResult agreement{
            std::move(shared_secret),
            local_identity->signing_public_key(),
            remote.identity_signing_key(),
            one_time_pre_key_id
        };
        return KeyExchangeInitiatorOutput{
            std::move(initiation),
            std::move(agreement)
        };
    }

    [[nodiscard]] KeyExchangeResult respond(
        const KeyExchangeInitiation& initiation
    ) const
    {
        auto local_identity = m_keys.get().identity();
        auto& runtime = m_runtime.get();

        auto signed_pre_key = m_keys.get().find_signed_prekey(
            initiation.signed_pre_key_id()
        );
        if (!signed_pre_key) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::KeyNotFound,
                "signed prekey is not available"
            };
        }

        std::array<std::byte, 32> initiator_dh_public{};
        runtime.ed25519_public_to_x25519(
            initiation.initiator_identity_signing_key().span(),
            initiator_dh_public
        );
        std::vector<std::byte> input_key;
        input_key.reserve(
            initiation.one_time_pre_key_id().has_value() ? 128U : 96U
        );

        append_dh(
            input_key,
            signed_pre_key->key_pair().secret_key().span(),
            initiator_dh_public
        );
        append_dh(
            input_key,
            local_identity->dh_key_pair().secret_key().span(),
            initiation.initiator_ephemeral_key().span()
        );
        append_dh(
            input_key,
            signed_pre_key->key_pair().secret_key().span(),
            initiation.initiator_ephemeral_key().span()
        );

        std::shared_ptr<OneTimePreKey> one_time_pre_key;
        if (initiation.one_time_pre_key_id().has_value()) {
            one_time_pre_key = m_keys.get().consume_one_time_prekey(
                *initiation.one_time_pre_key_id()
            );
            append_dh(
                input_key,
                one_time_pre_key->key_pair().secret_key().span(),
                initiation.initiator_ephemeral_key().span()
            );
        }

        SecretKey shared_secret = derive_shared_secret(input_key);
        runtime.zeroize(input_key);
        runtime.zeroize(initiator_dh_public);

        return KeyExchangeResult{
            std::move(shared_secret),
            initiation.initiator_identity_signing_key(),
            local_identity->signing_public_key(),
            initiation.one_time_pre_key_id()
        };
    }

private:
    void append_dh(
        std::vector<std::byte>& out,
        std::span<const std::byte> secret,
        std::span<const std::byte> public_key
    ) const
    {
        SecureBytes<32> dh{};
        m_runtime.get().x25519(secret, public_key, dh.span());
        const auto bytes = dh.span();
        out.insert(out.end(), bytes.begin(), bytes.end());
    }

    [[nodiscard]] SecretKey derive_shared_secret(
        std::span<const std::byte> input_key
    ) const
    {
        constexpr std::string_view info_text = "protify-x3dh-v1";
        const auto* info_bytes = reinterpret_cast<const std::byte*>(info_text.data());
        const std::span<const std::byte> info{info_bytes, info_text.size()};
        std::array<std::byte, 32> salt{};
        std::array<std::byte, 32> secret_bytes{};
        m_runtime.get().hkdf_sha256(salt, input_key, info, secret_bytes);
        SecretKey secret{secret_bytes};
        m_runtime.get().zeroize(secret_bytes);
        return secret;
    }

    std::reference_wrapper<SodiumRuntime> m_runtime;
    std::reference_wrapper<KeyStore> m_keys;
};

} // namespace crypto
