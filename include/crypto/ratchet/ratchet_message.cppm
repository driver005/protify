/**
 * @brief Serialized ratchet ciphertext: header, nonce, and authenticated ciphertext.
 *
 * Wire layout:
 * - bytes 0..39: `RatchetHeader`
 * - bytes 40..63: 24-byte AEAD nonce
 * - bytes 64..end: ciphertext followed by 16-byte authentication tag
 *
 * Minimum encoded size is 80 bytes (40 + 24 + 16). `parse()` enforces both structure and the
 * configured maximum message size before any crypto operation.
 */
export module crypto:ratchet_message;

import std;
import :nonce;
import :ratchet_header;
import error;

export namespace crypto {

/** @brief Value type for a complete encrypted ratchet message. */
class RatchetMessage
{
public:
    /**
     * @brief Wraps header, nonce, and ciphertext with tag.
     * @throws CryptoError with `InvalidMessage` if ciphertext is shorter than the 16-byte tag.
     */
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

    /** @brief Authenticated ratchet header. */
    [[nodiscard]] const RatchetHeader& header() const noexcept
    {
        return m_header;
    }

    /** @brief Per-message AEAD nonce. */
    [[nodiscard]] const Nonce& nonce() const noexcept
    {
        return m_nonce;
    }

    /** @brief Ciphertext bytes followed by 16-byte Poly1305 tag. */
    [[nodiscard]] std::span<const std::byte> ciphertext() const noexcept
    {
        return {m_ciphertext.data(), m_ciphertext.size()};
    }

    /**
     * @brief Serializes header, nonce, and ciphertext.
     * @return Encoded message bytes.
     */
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

    /**
     * @brief Parses and validates an encoded ratchet message.
     * @param bytes encoded message bytes.
     * @param max_size configured maximum allowed serialized size.
     * @return Decoded message.
     * @throws CryptoError with `MessageTooLarge`, `InvalidMessage`, or `InvalidHeader` on violation.
     */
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
