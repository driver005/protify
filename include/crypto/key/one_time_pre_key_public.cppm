export module crypto:one_time_pre_key_public;

import :public_key;

export namespace crypto {

class OneTimePreKeyPublic
{
public:
    OneTimePreKeyPublic(std::uint32_t id, PublicKey key) :
        m_id{id},
        m_key{std::move(key)}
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

private:
    std::uint32_t m_id;
    PublicKey m_key;
};

} // namespace crypto
