export module crypto:signed_pre_key_public;

import :public_key;
import :signature;

export namespace crypto {

class SignedPreKeyPublic
{
public:
    SignedPreKeyPublic(std::uint32_t id, PublicKey key, Signature signature) :
        m_id{id},
        m_key{std::move(key)},
        m_signature{std::move(signature)}
    {
    }

    [[nodiscard]] std::uint32_t id() const noexcept
    {
        return m_id;
    }

    [[nodiscard]] const PublicKey& key() const noexcept
    {
        return m_key;
    }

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
