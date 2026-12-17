export module crypto:ratchet_header;

import std;
import :public_key;
import error;

export namespace crypto {

class RatchetHeader
{
public:
    RatchetHeader(
        PublicKey ratchet_key,
        std::uint32_t previous_chain_length,
        std::uint32_t message_number
    ) :
        m_ratchet_key{std::move(ratchet_key)},
        m_previous_chain_length{previous_chain_length},
        m_message_number{message_number}
    {
    }

    [[nodiscard]] const PublicKey& ratchet_key() const noexcept
    {
        return m_ratchet_key;
    }

    [[nodiscard]] std::uint32_t previous_chain_length() const noexcept
    {
        return m_previous_chain_length;
    }

    [[nodiscard]] std::uint32_t message_number() const noexcept
    {
        return m_message_number;
    }

    [[nodiscard]] std::array<std::byte, 40> to_bytes() const noexcept
    {
        std::array<std::byte, 40> out{};
        const auto key = m_ratchet_key.span();
        std::copy(key.begin(), key.end(), out.begin());
        out[32] = static_cast<std::byte>((m_previous_chain_length >> 24U) & 0xffU);
        out[33] = static_cast<std::byte>((m_previous_chain_length >> 16U) & 0xffU);
        out[34] = static_cast<std::byte>((m_previous_chain_length >> 8U) & 0xffU);
        out[35] = static_cast<std::byte>(m_previous_chain_length & 0xffU);
        out[36] = static_cast<std::byte>((m_message_number >> 24U) & 0xffU);
        out[37] = static_cast<std::byte>((m_message_number >> 16U) & 0xffU);
        out[38] = static_cast<std::byte>((m_message_number >> 8U) & 0xffU);
        out[39] = static_cast<std::byte>(m_message_number & 0xffU);
        return out;
    }

    [[nodiscard]] static RatchetHeader from_bytes(std::span<const std::byte> bytes)
    {
        if (bytes.size() != 40) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidHeader,
                "ratchet header must be 40 bytes"
            };
        }
        PublicKey key{bytes.subspan(0, 32)};
        auto read_u32 = [bytes](std::size_t offset) -> std::uint32_t
        {
            return (std::to_integer<std::uint32_t>(bytes[offset]) << 24U)
                 | (std::to_integer<std::uint32_t>(bytes[offset + 1]) << 16U)
                 | (std::to_integer<std::uint32_t>(bytes[offset + 2]) << 8U)
                 | std::to_integer<std::uint32_t>(bytes[offset + 3]);
        };
        return RatchetHeader{
            std::move(key),
            read_u32(32),
            read_u32(36)
        };
    }

private:
    PublicKey m_ratchet_key;
    std::uint32_t m_previous_chain_length;
    std::uint32_t m_message_number;
};

} // namespace crypto
