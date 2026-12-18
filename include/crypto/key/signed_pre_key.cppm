/**
 * @brief Secret signed-prekey record retained by a `KeyStore`.
 *
 * Contains the X25519 key pair and the Ed25519 signature over `key_pair().public_key().span()`.
 * The record is move-only so the secret half is zeroized when dropped.
 */
export module crypto:signed_pre_key;

import std;
import :signature;
import :x25519_key_pair;

export namespace crypto {

/** @brief Move-only signed-prekey record: id, X25519 key pair, and Ed25519 signature. */
class SignedPreKey
{
public:
    /** @brief Wraps an id, key pair, and signature. */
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

    /** @brief Monotonic signed-prekey identifier. */
    [[nodiscard]] std::uint32_t id() const noexcept
    {
        return m_id;
    }

    /** @brief X25519 key pair used for key agreement and initial ratchet setup. */
    [[nodiscard]] const X25519KeyPair& key_pair() const noexcept
    {
        return m_key_pair;
    }

    /** @brief Signature over the signed-prekey public key bytes. */
    [[nodiscard]] const Signature& signature() const noexcept
    {
        return m_signature;
    }

    /** @brief Explicitly duplicates the record and its secret key. */
    [[nodiscard]] SignedPreKey clone() const
    {
        return SignedPreKey{m_id, m_key_pair.clone(), m_signature};
    }

    /** @brief Zeroizes the key pair and clears id/signature. */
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
