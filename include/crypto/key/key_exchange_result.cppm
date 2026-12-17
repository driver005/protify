export module crypto:key_exchange_result;

import std;
import :public_key;
import :secret_key;

export namespace crypto {

class KeyExchangeResult
{
public:
    KeyExchangeResult(
        SecretKey shared_secret,
        PublicKey initiator_identity_signing_key,
        PublicKey responder_identity_signing_key,
        std::optional<std::uint32_t> one_time_pre_key_id
    ) :
        m_shared_secret{std::move(shared_secret)},
        m_initiator_identity_signing_key{std::move(initiator_identity_signing_key)},
        m_responder_identity_signing_key{std::move(responder_identity_signing_key)},
        m_one_time_pre_key_id{one_time_pre_key_id}
    {
    }

    KeyExchangeResult(const KeyExchangeResult&) = delete;
    KeyExchangeResult& operator=(const KeyExchangeResult&) = delete;
    KeyExchangeResult(KeyExchangeResult&&) noexcept = default;
    KeyExchangeResult& operator=(KeyExchangeResult&&) noexcept = default;
    ~KeyExchangeResult() = default;

    [[nodiscard]] SecretKey take_shared_secret() noexcept
    {
        return std::move(m_shared_secret);
    }

    [[nodiscard]] const PublicKey& initiator_identity_signing_key() const noexcept
    {
        return m_initiator_identity_signing_key;
    }

    [[nodiscard]] const PublicKey& responder_identity_signing_key() const noexcept
    {
        return m_responder_identity_signing_key;
    }

    [[nodiscard]] std::optional<std::uint32_t> one_time_pre_key_id() const noexcept
    {
        return m_one_time_pre_key_id;
    }

    [[nodiscard]] std::vector<std::byte> associated_data() const
    {
        std::vector<std::byte> data;
        data.reserve(64);
        const auto initiator = m_initiator_identity_signing_key.span();
        data.insert(data.end(), initiator.begin(), initiator.end());
        const auto responder = m_responder_identity_signing_key.span();
        data.insert(data.end(), responder.begin(), responder.end());
        return data;
    }

    void clear() noexcept
    {
        m_shared_secret.clear();
        m_initiator_identity_signing_key = {};
        m_responder_identity_signing_key = {};
        m_one_time_pre_key_id.reset();
    }

private:
    SecretKey m_shared_secret;
    PublicKey m_initiator_identity_signing_key;
    PublicKey m_responder_identity_signing_key;
    std::optional<std::uint32_t> m_one_time_pre_key_id;
};

} // namespace crypto
