export module crypto:one_time_pre_key;

import :x25519_key_pair;

export namespace crypto {

class OneTimePreKey
{
public:
    OneTimePreKey(std::uint32_t id, X25519KeyPair key_pair) :
        m_id{id},
        m_key_pair{std::move(key_pair)}
    {
    }

    OneTimePreKey(const OneTimePreKey&) = delete;
    OneTimePreKey& operator=(const OneTimePreKey&) = delete;
    OneTimePreKey(OneTimePreKey&&) noexcept = default;
    OneTimePreKey& operator=(OneTimePreKey&&) noexcept = default;
    ~OneTimePreKey() = default;

    [[nodiscard]] std::uint32_t id() const noexcept
    {
        return m_id;
    }

    [[nodiscard]] const X25519KeyPair& key_pair() const noexcept
    {
        return m_key_pair;
    }

    [[nodiscard]] OneTimePreKey clone() const
    {
        return OneTimePreKey{m_id, m_key_pair.clone()};
    }

    void clear() noexcept
    {
        m_id = 0;
        m_key_pair.clear();
    }

private:
    std::uint32_t m_id;
    X25519KeyPair m_key_pair;
};

} // namespace crypto
