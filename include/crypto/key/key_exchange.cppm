/**
 * @brief X3DH-style key agreement between a local `KeyStore` and a remote `PreKeyBundle`.
 *
 * Initiator side (`initiate`):
 * 1. Verifies the signed-prekey Ed25519 signature under the remote identity signing key.
 * 2. Converts the remote Ed25519 identity public key to an X25519 public key.
 * 3. Generates a fresh ephemeral X25519 key pair.
 * 4. Appends DH outputs in fixed order:
 *    `DH(local identity DH, remote signed prekey)`,
 *    `DH(ephemeral, remote identity DH)`,
 *    `DH(ephemeral, remote signed prekey)`,
 *    and optionally `DH(ephemeral, remote one-time prekey)`.
 * 5. Runs HKDF-SHA256 with a 32-byte zero salt and info `protify-x3dh-v1`.
 *
 * Responder side (`respond`):
 * 1. Looks up the selected signed prekey in the local `KeyStore`.
 * 2. Converts the initiator identity signing key to X25519.
 * 3. Consumes the selected one-time prekey exactly once, if present.
 * 4. Performs the mirrored DH operations in the same order and derives the shared secret.
 *
 * Associated data is derived by `KeyExchangeResult` as initiator identity signing key followed by
 * responder identity signing key. Secret DH outputs and the concatenated input key are zeroized
 * before returning.
 */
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

/** @brief Stateless key-agreement service using injected runtime and key store. */
class KeyExchange
{
public:
    /**
     * @brief Binds key agreement to an explicit runtime and local key store.
     * @param runtime injected crypto runtime.
     * @param keys local key store providing identity and responder prekeys.
     */
    KeyExchange(SodiumRuntime& runtime, KeyStore& keys) :
        m_runtime{runtime},
        m_keys{keys}
    {
    }

    /**
     * @brief Initiates key agreement against a remote prekey bundle.
     * @param remote validated public prekey bundle.
     * @return Initiation payload for the responder plus local agreement result for ratchet setup.
     * @throws CryptoError with `InvalidSignature` for a bad signed-prekey signature,
     *         `KeyNotFound` if local identity is missing, or key/error codes from key conversion
     *         and HKDF primitives.
     */
    [[nodiscard]] KeyExchangeInitiatorOutput initiate(
        const PreKeyBundle& remote
    ) const
    {
        auto local_identity = m_keys.get().identity();
        auto& runtime = m_runtime.get();

        // The bundle signature must verify over the signed-prekey public key before use.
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

        // Convert the remote Ed25519 identity key into its X25519 DH counterpart.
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

        // Initiator DH order: IK_A*SPK_B, EK_A*IK_B, EK_A*SPK_B, optional EK_A*OPK_B.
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

    /**
     * @brief Responds to an incoming key-exchange initiation.
     *
     * Consumes the one-time prekey named by the initiation after local key validation; a missing or
     * already-consumed OPK rejects with `KeyNotFound`. The signed prekey may be current or retained
     * previous; unknown ids reject with `KeyNotFound`.
     *
     * @param initiation parsed initiation payload from the initiator.
     * @return Agreement result with shared secret, identities, and consumed OPK id.
     * @throws CryptoError on missing keys, invalid public keys, or primitive failures.
     */
    [[nodiscard]] KeyExchangeResult respond(
        const KeyExchangeInitiation& initiation
    ) const
    {
        auto local_identity = m_keys.get().identity();
        auto& runtime = m_runtime.get();

        // Responder uses the selected signed prekey and optional one-time prekey from the store.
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

        // Consume the OPK only after validating the other DH inputs; its secret is dropped
        // when the local shared_ptr leaves scope.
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
    /**
     * @brief Computes one X25519 DH output and appends its 32 bytes to `out`.
     * @throws CryptoError if either key is invalid or the shared secret is all-zero.
     */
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

    /**
     * @brief HKDF-SHA256 derives the 32-byte shared secret from concatenated DH outputs.
     * @param input_key concatenated DH shared secrets.
     * @return Derived 32-byte secret key.
     */
    [[nodiscard]] SecretKey derive_shared_secret(
        std::span<const std::byte> input_key
    ) const
    {
        // Fixed domain-separated HKDF info string; both sides must use identical salt/info/order.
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
