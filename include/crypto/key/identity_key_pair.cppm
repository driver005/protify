/**
 * @brief Long-term identity key pair combining Ed25519 signing and X25519 key agreement keys.
 *
 * The 32-byte Ed25519 seed is kept as the signing secret. Its public signing key is derived with
 * Ed25519, and the corresponding X25519 DH key pair is obtained through libsodium's
 * Ed25519-to-Curve25519 conversion. Signed prekeys are signed with the Ed25519 key; key agreement
 * uses the converted X25519 identity key.
 */
export module crypto:identity_key_pair;

import std;
import :public_key;
import :secret_key;
import :sodium_runtime;
import :x25519_key_pair;

export namespace crypto {

/** @brief Move-only identity key pair with Ed25519 signing and X25519 DH halves. */
class IdentityKeyPair
{
public:
    /**
     * @brief Generates a random identity key and derives signing and DH public keys.
     * @param runtime injected crypto runtime.
     */
    explicit IdentityKeyPair(SodiumRuntime& runtime) :
        m_signing_secret{runtime},
        m_signing_public{derive_signing_public(runtime, m_signing_secret)},
        m_dh_key_pair{derive_dh_key_pair(runtime, m_signing_secret)}
    {
    }

    IdentityKeyPair(const IdentityKeyPair&) = delete;
    IdentityKeyPair& operator=(const IdentityKeyPair&) = delete;
    IdentityKeyPair(IdentityKeyPair&&) noexcept = default;
    IdentityKeyPair& operator=(IdentityKeyPair&&) noexcept = default;
    ~IdentityKeyPair() = default;

    /** @brief Ed25519 secret seed used for signing. */
    [[nodiscard]] const SecretKey& signing_secret_key() const noexcept
    {
        return m_signing_secret;
    }

    /** @brief Ed25519 public key published in prekey bundles and handshakes. */
    [[nodiscard]] const PublicKey& signing_public_key() const noexcept
    {
        return m_signing_public;
    }

    /** @brief X25519 key pair derived from the Ed25519 identity key. */
    [[nodiscard]] const X25519KeyPair& dh_key_pair() const noexcept
    {
        return m_dh_key_pair;
    }

    /**
     * @brief Explicitly duplicates the full identity key pair.
     * @return Independent copy of signing and DH secret material.
     */
    [[nodiscard]] IdentityKeyPair clone() const
    {
        std::array<std::byte, 32> signing_secret_bytes{};
        std::copy(
            m_signing_secret.span().begin(),
            m_signing_secret.span().end(),
            signing_secret_bytes.begin()
        );
        std::array<std::byte, 32> x_secret_bytes{};
        std::copy(
            m_dh_key_pair.secret_key().span().begin(),
            m_dh_key_pair.secret_key().span().end(),
            x_secret_bytes.begin()
        );
        return IdentityKeyPair{
            SecretKey{signing_secret_bytes},
            m_signing_public,
            X25519KeyPair{SecretKey{x_secret_bytes}, m_dh_key_pair.public_key()}
        };
    }

    /** @brief Zeroizes both secret halves and clears public keys. */
    void clear() noexcept
    {
        m_signing_secret.clear();
        m_signing_public = {};
        m_dh_key_pair.clear();
    }

private:
    IdentityKeyPair(SecretKey signing_secret, PublicKey signing_public, X25519KeyPair dh_key_pair) :
        m_signing_secret{std::move(signing_secret)},
        m_signing_public{std::move(signing_public)},
        m_dh_key_pair{std::move(dh_key_pair)}
    {
    }

    static PublicKey derive_signing_public(SodiumRuntime& runtime, const SecretKey& secret)
    {
        std::array<std::byte, 32> public_bytes{};
        runtime.ed25519_public_from_secret(secret.span(), public_bytes);
        return PublicKey{public_bytes};
    }

    static X25519KeyPair derive_dh_key_pair(SodiumRuntime& runtime, const SecretKey& secret)
    {
        std::array<std::byte, 32> x_secret_bytes{};
        runtime.ed25519_secret_to_x25519(secret.span(), x_secret_bytes);
        SecretKey x_secret{x_secret_bytes};
        runtime.zeroize(x_secret_bytes);
        return X25519KeyPair{runtime, std::move(x_secret)};
    }

    SecretKey m_signing_secret;
    PublicKey m_signing_public;
    X25519KeyPair m_dh_key_pair;
};

} // namespace crypto
