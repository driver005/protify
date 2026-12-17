export module crypto:x25519_key_pair;

import std;
import :public_key;
import :secret_key;
import :sodium_runtime;

export namespace crypto {

class X25519KeyPair
{
public:
    explicit X25519KeyPair(SodiumRuntime& runtime) :
        m_secret{runtime},
        m_public{}
    {
        std::array<std::byte, 32> public_bytes{};
        runtime.x25519_base(m_secret.span(), public_bytes);
        m_public = PublicKey{public_bytes};
    }

    X25519KeyPair(SodiumRuntime& runtime, SecretKey secret) :
        m_secret{std::move(secret)},
        m_public{}
    {
        std::array<std::byte, 32> public_bytes{};
        runtime.x25519_base(m_secret.span(), public_bytes);
        m_public = PublicKey{public_bytes};
    }

    X25519KeyPair(SecretKey secret, PublicKey public_key) :
        m_secret{std::move(secret)},
        m_public{std::move(public_key)}
    {
    }

    X25519KeyPair(const X25519KeyPair&) = delete;
    X25519KeyPair& operator=(const X25519KeyPair&) = delete;
    X25519KeyPair(X25519KeyPair&&) noexcept = default;
    X25519KeyPair& operator=(X25519KeyPair&&) noexcept = default;
    ~X25519KeyPair() = default;

    [[nodiscard]] const SecretKey& secret_key() const noexcept
    {
        return m_secret;
    }

    [[nodiscard]] const PublicKey& public_key() const noexcept
    {
        return m_public;
    }

    [[nodiscard]] X25519KeyPair clone() const
    {
        return X25519KeyPair{m_secret.clone(), m_public};
    }

    void clear() noexcept
    {
        m_secret.clear();
        m_public = {};
    }

private:
    SecretKey m_secret;
    PublicKey m_public;
};

} // namespace crypto
