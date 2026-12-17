export module crypto:signed_pre_key;

import std;
import :signature;
import :x25519_key_pair;

export namespace crypto {

class SignedPreKey
{
public:
    SignedPreKey(std::uint32_t id, X25519KeyPair key_pair, Signature signature) :
        m_id{id},
        m_key_pair{std::move(key_pair)},
        m_signature{signature}
    {
    }

    SignedPreKey(const SignedPreKey&) = delete;
    SignedPreKey& operator=(const SignedPreKey&) = delete;
    SignedPreKey(SignedPreKey&&) noexcept = default;
    SignedPreKey& operator=(SignedPreKey&&) noexcept = default;
    ~SignedPreKey() = default;

    [[nodiscard]] std::uint32_t id() const noexcept
    {
        return m_id;
    }

    [[nodiscard]] const X25519KeyPair& key_pair() const noexcept
    {
        return m_key_pair;
    }

    [[nodiscard]] const Signature& signature() const noexcept
    {
        return m_signature;
    }

    [[nodiscard]] SignedPreKey clone() const
    {
        return SignedPreKey{m_id, m_key_pair.clone(), m_signature};
    }

    void clear() noexcept
    {
        m_id = 0;
        m_key_pair.clear();
        m_signature = {};
    }

private:
    std::uint32_t m_id;
    X25519KeyPair m_key_pair;
    Signature m_signature;
};

} // namespace crypto
