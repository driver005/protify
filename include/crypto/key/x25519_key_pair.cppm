/**
 * @brief X25519 key pair owning one secret key and its derived public key.
 *
 * Move-only because the secret half is zeroizing. `clone()` is used when a session or transaction
 * needs an independent copy of the key material.
 */
export module crypto:x25519_key_pair;

import std;
import :public_key;
import :secret_key;
import :sodium_runtime;

export namespace crypto {

/** @brief Move-only X25519 key pair. */
class X25519KeyPair
{
public:
    /**
     * @brief Generates a fresh random X25519 key pair and derives its public key.
     * @param runtime injected crypto runtime.
     */
    explicit X25519KeyPair(SodiumRuntime& runtime) :
        m_secret{runtime},
        m_public{}
    {
        std::array<std::byte, 32> public_bytes{};
        runtime.x25519_base(m_secret.span(), public_bytes);
        m_public = PublicKey{public_bytes};
    }

    /**
     * @brief Wraps an existing secret key and derives its X25519 public key.
     * @param runtime injected crypto runtime.
     * @param secret secret scalar moved into the pair.
     */
    X25519KeyPair(SodiumRuntime& runtime, SecretKey secret) :
        m_secret{std::move(secret)},
        m_public{}
    {
        std::array<std::byte, 32> public_bytes{};
        runtime.x25519_base(m_secret.span(), public_bytes);
        m_public = PublicKey{public_bytes};
    }

    /**
     * @brief Wraps already-known secret/public halves.
     * @note Caller is responsible for ensuring the public half matches the secret half.
     */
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

    /** @brief Secret scalar bytes. */
    [[nodiscard]] const SecretKey& secret_key() const noexcept
    {
        return m_secret;
    }

    /** @brief Public key derived from the secret scalar. */
    [[nodiscard]] const PublicKey& public_key() const noexcept
    {
        return m_public;
    }

    /** @brief Explicitly duplicates the key pair. */
    [[nodiscard]] X25519KeyPair clone() const
    {
        return X25519KeyPair{m_secret.clone(), m_public};
    }

    /** @brief Zeroizes the secret half and clears the public key. */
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
