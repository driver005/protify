/**
 * @brief Public portion of a signed prekey, published in `PreKeyBundle`.
 *
 * Carries no secret material and can be copied/serialized. The signature verifies
 * `key().span()` under the owner's Ed25519 identity signing key.
 */
export module crypto:signed_pre_key_public;

import :public_key;
import :signature;

export namespace crypto {

/** @brief Public signed-prekey record with id, public key, and signature. */
class SignedPreKeyPublic
{
public:
    /** @brief Wraps public signed-prekey fields. */
    SignedPreKeyPublic(std::uint32_t id, PublicKey key, Signature signature) :
        m_id{id},
        m_key{std::move(key)},
        m_signature{std::move(signature)}
    {
    }

    /** @brief Signed-prekey identifier. */
    [[nodiscard]] std::uint32_t id() const noexcept
    {
        return m_id;
    }

    /** @brief X25519 public key signed by the owner's identity key. */
    [[nodiscard]] const PublicKey& key() const noexcept
    {
        return m_key;
    }

    /** @brief Signature over `key().span()`. */
    [[nodiscard]] const Signature& signature() const noexcept
    {
        return m_signature;
    }

private:
    std::uint32_t m_id;
    PublicKey m_key;
    Signature m_signature;
};

} // namespace crypto
