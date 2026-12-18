/**
 * @brief Shared secret and identity metadata produced by key exchange.
 *
 * Both initiator and responder obtain the same fields. `associated_data()` builds the base AD used
 * by ratchet AEAD: `initiator_identity_signing_key || responder_identity_signing_key` (64 bytes).
 * The shared secret is move-only and is released through `take_shared_secret()`.
 */
export module crypto:key_exchange_result;

import std;
import :public_key;
import :secret_key;

export namespace crypto {

/** @brief Move-only key-agreement result carrying the shared secret and identity context. */
class KeyExchangeResult
{
public:
    /** @brief Wraps shared secret, identity public keys, and optional consumed OPK id. */
    KeyExchangeResult(
        SecretKey shared_secret,
        PublicKey initiator_identity_signing_key,
        PublicKey responder_identity_signing_key,
        std::optional<std::uint32_t> one_time_pre_key_id
    ) :
        m_shared_secret{std::move(shared_secret)},
        m_initiator_identity_signing_key{std::move(initiator_identity_signing_key)},
        m_responder_identity_signing_key{std::move(responder_identity_signing_key)},
        m_one_time_pre_key_id{one_time_pre_key_id}
    {
    }

    KeyExchangeResult(const KeyExchangeResult&) = delete;
    KeyExchangeResult& operator=(const KeyExchangeResult&) = delete;
    KeyExchangeResult(KeyExchangeResult&&) noexcept = default;
    KeyExchangeResult& operator=(KeyExchangeResult&&) noexcept = default;
    ~KeyExchangeResult() = default;

    /**
     * @brief Moves the shared secret out exactly once.
     * @return 32-byte shared secret; source secret is zeroized by the move.
     */
    [[nodiscard]] SecretKey take_shared_secret() noexcept
    {
        return std::move(m_shared_secret);
    }

    /** @brief Initiator Ed25519 identity signing public key. */
    [[nodiscard]] const PublicKey& initiator_identity_signing_key() const noexcept
    {
        return m_initiator_identity_signing_key;
    }

    /** @brief Responder Ed25519 identity signing public key. */
    [[nodiscard]] const PublicKey& responder_identity_signing_key() const noexcept
    {
        return m_responder_identity_signing_key;
    }

    /** @brief One-time prekey used by the handshake, if any. */
    [[nodiscard]] std::optional<std::uint32_t> one_time_pre_key_id() const noexcept
    {
        return m_one_time_pre_key_id;
    }

    /**
     * @brief Builds base associated data for ratchet AEAD.
     * @return Concatenation of initiator then responder Ed25519 identity public keys (64 bytes).
     */
    [[nodiscard]] std::vector<std::byte> associated_data() const
    {
        std::vector<std::byte> data;
        data.reserve(64);
        const auto initiator = m_initiator_identity_signing_key.span();
        data.insert(data.end(), initiator.begin(), initiator.end());
        const auto responder = m_responder_identity_signing_key.span();
        data.insert(data.end(), responder.begin(), responder.end());
        return data;
    }

    /** @brief Clears secret and public fields. */
    void clear() noexcept
    {
        m_shared_secret.clear();
        m_initiator_identity_signing_key = {};
        m_responder_identity_signing_key = {};
        m_one_time_pre_key_id.reset();
    }

private:
    SecretKey m_shared_secret;
    PublicKey m_initiator_identity_signing_key;
    PublicKey m_responder_identity_signing_key;
    std::optional<std::uint32_t> m_one_time_pre_key_id;
};

} // namespace crypto
