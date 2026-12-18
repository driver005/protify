/**
 * @brief Public prekey bundle published by a responder for outbound session creation.
 *
 * Fields:
 * - identity signing key (Ed25519, converted to X25519 during key exchange),
 * - current signed prekey (X25519 public key + Ed25519 signature),
 * - optional one-time prekey (id + X25519 public key).
 *
 * `KeyExchange::initiate` verifies the signed-prekey signature before using this bundle.
 */
export module crypto:pre_key_bundle;

import std;
import :one_time_pre_key_public;
import :public_key;
import :signed_pre_key_public;

export namespace crypto {

/** @brief Public bundle of identity, signed-prekey, and optional one-time-prekey data. */
class PreKeyBundle
{
public:
    /** @brief Wraps validated public bundle values. */
    PreKeyBundle(
        PublicKey identity_signing_key,
        SignedPreKeyPublic signed_pre_key,
        std::optional<OneTimePreKeyPublic> one_time_pre_key
    ) :
        m_identity_signing_key{std::move(identity_signing_key)},
        m_signed_pre_key{std::move(signed_pre_key)},
        m_one_time_pre_key{std::move(one_time_pre_key)}
    {
    }

    /** @brief Owner's Ed25519 identity signing public key. */
    [[nodiscard]] const PublicKey& identity_signing_key() const noexcept
    {
        return m_identity_signing_key;
    }

    /** @brief Current signed prekey and its signature. */
    [[nodiscard]] const SignedPreKeyPublic& signed_pre_key() const noexcept
    {
        return m_signed_pre_key;
    }

    /** @brief Optional one-time prekey selected from the owner's store. */
    [[nodiscard]] const std::optional<OneTimePreKeyPublic>& one_time_pre_key() const noexcept
    {
        return m_one_time_pre_key;
    }

private:
    PublicKey m_identity_signing_key;
    SignedPreKeyPublic m_signed_pre_key;
    std::optional<OneTimePreKeyPublic> m_one_time_pre_key;
};

} // namespace crypto
