/**
 * @brief Public portion of a one-time prekey, published in `PreKeyBundle`.
 *
 * Carries only the id and X25519 public key. The corresponding secret is consumed by the responder
 * exactly once during `KeyExchange::respond`.
 */
export module crypto:one_time_pre_key_public;

import :public_key;

export namespace crypto {

/** @brief Public one-time-prekey record with id and public key. */
class OneTimePreKeyPublic
{
public:
    /** @brief Wraps public one-time-prekey fields. */
    OneTimePreKeyPublic(std::uint32_t id, PublicKey key) :
        m_id{id},
        m_key{std::move(key)}
    {
    }

    /** @brief One-time-prekey identifier. */
    [[nodiscard]] std::uint32_t id() const noexcept
    {
        return m_id;
    }

    /** @brief X25519 public key for the optional fourth X3DH DH operation. */
    [[nodiscard]] const PublicKey& key() const noexcept
    {
        return m_key;
    }

private:
    std::uint32_t m_id;
    PublicKey m_key;
};

} // namespace crypto
