export module crypto:skipped_key_id;

import std;
import :public_key;

export namespace crypto {

class SkippedKeyId
{
public:
    SkippedKeyId(PublicKey ratchet_key, std::uint32_t message_number) :
        m_ratchet_key{std::move(ratchet_key)},
        m_message_number{message_number}
    {
    }

    [[nodiscard]] const PublicKey& ratchet_key() const noexcept
    {
        return m_ratchet_key;
    }

    [[nodiscard]] std::uint32_t message_number() const noexcept
    {
        return m_message_number;
    }

    auto operator<=>(const SkippedKeyId&) const noexcept = default;

private:
    PublicKey m_ratchet_key;
    std::uint32_t m_message_number;
};

} // namespace crypto
