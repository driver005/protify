/**
 * @brief 24-byte XChaCha20-Poly1305 IETF nonce value.
 *
 * Each encrypted message generates a fresh random nonce. The nonce is serialized in the message
 * and supplied to AEAD decryption; it is not secret.
 */
export module crypto:nonce;

import std;
import error;

export namespace crypto {

/** @brief Fixed 24-byte AEAD nonce wrapper. */
class Nonce
{
public:
    /** @brief Creates an all-zero placeholder nonce. */
    Nonce() = default;

    /**
     * @brief Copies a 24-byte nonce from a span.
     * @throws CryptoError with `InvalidArgument` if input is not 24 bytes.
     */
    explicit Nonce(std::span<const std::byte> bytes)
    {
        if (bytes.size() != 24) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidArgument,
                "nonce must be 24 bytes"
            };
        }
        std::copy(bytes.begin(), bytes.end(), m_bytes.begin());
    }

    /** @brief Copies a 24-byte array. */
    explicit Nonce(const std::array<std::byte, 24>& bytes) :
        m_bytes{bytes}
    {
    }

    /** @brief Read-only nonce bytes. */
    [[nodiscard]] std::span<const std::byte> span() const noexcept
    {
        return {m_bytes.data(), m_bytes.size()};
    }

    /** @brief Raw 24-byte nonce array. */
    [[nodiscard]] const std::array<std::byte, 24>& bytes() const noexcept
    {
        return m_bytes;
    }

private:
    std::array<std::byte, 24> m_bytes{};
};

} // namespace crypto
