export module crypto:ratchet_message;

import std;
import :nonce;
import :ratchet_header;
import error;

export namespace crypto {

class RatchetMessage
{
public:
    RatchetMessage(
        RatchetHeader header,
        Nonce nonce,
        std::vector<std::byte> ciphertext
    ) :
        m_header{std::move(header)},
        m_nonce{std::move(nonce)},
        m_ciphertext{std::move(ciphertext)}
    {
        if (m_ciphertext.size() < 16) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidMessage,
                "ratchet ciphertext is too short"
            };
        }
    }

    [[nodiscard]] const RatchetHeader& header() const noexcept
    {
        return m_header;
    }

    [[nodiscard]] const Nonce& nonce() const noexcept
    {
        return m_nonce;
    }

    [[nodiscard]] std::span<const std::byte> ciphertext() const noexcept
    {
        return {m_ciphertext.data(), m_ciphertext.size()};
    }

    [[nodiscard]] std::vector<std::byte> serialize() const
    {
        std::vector<std::byte> out;
        out.reserve(40 + 24 + m_ciphertext.size());
        const auto header_bytes = m_header.to_bytes();
        out.insert(out.end(), header_bytes.begin(), header_bytes.end());
        const auto nonce_bytes = m_nonce.bytes();
        out.insert(out.end(), nonce_bytes.begin(), nonce_bytes.end());
        out.insert(out.end(), m_ciphertext.begin(), m_ciphertext.end());
        return out;
    }

    [[nodiscard]] static RatchetMessage parse(
        std::span<const std::byte> bytes,
        std::size_t max_size
    )
    {
        if (bytes.size() > max_size) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::MessageTooLarge,
                "ratchet message exceeds configured size limit"
            };
        }
        if (bytes.size() < 40 + 24 + 16) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidMessage,
                "ratchet message is too short"
            };
        }
        RatchetHeader header = RatchetHeader::from_bytes(bytes.subspan(0, 40));
        Nonce nonce{bytes.subspan(40, 24)};
        const auto ciphertext_span = bytes.subspan(64);
        std::vector<std::byte> ciphertext(
            ciphertext_span.begin(),
            ciphertext_span.end()
        );
        return RatchetMessage{
            std::move(header),
            std::move(nonce),
            std::move(ciphertext)
        };
    }

private:
    RatchetHeader m_header;
    Nonce m_nonce;
    std::vector<std::byte> m_ciphertext;
};

} // namespace crypto
