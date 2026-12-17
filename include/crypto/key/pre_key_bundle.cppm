export module crypto:pre_key_bundle;

import std;
import :one_time_pre_key_public;
import :public_key;
import :signed_pre_key_public;

export namespace crypto {

class PreKeyBundle
{
public:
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

    [[nodiscard]] const PublicKey& identity_signing_key() const noexcept
    {
        return m_identity_signing_key;
    }

    [[nodiscard]] const SignedPreKeyPublic& signed_pre_key() const noexcept
    {
        return m_signed_pre_key;
    }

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
