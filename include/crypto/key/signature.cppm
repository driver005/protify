/**
 * @brief 64-byte Ed25519 signature value.
 *
 * Signed prekey records carry a signature over the signed-prekey public key bytes. Verification
 * happens in `KeyExchange::initiate` before any key agreement DH operation.
 */
export module crypto:signature;

import std;
import error;

export namespace crypto {

/** @brief Fixed 64-byte signature with value ordering. */
class Signature
{
public:
    /** @brief Creates an all-zero placeholder signature. */
    Signature() = default;

    /**
     * @brief Copies a 64-byte signature from a span.
     * @throws CryptoError with `ErrorCode::InvalidSignature` if input is not 64 bytes.
     */
    explicit Signature(std::span<const std::byte> bytes)
    {
        if (bytes.size() != 64) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidSignature,
                "signature must be 64 bytes"
            };
        }
        std::copy(bytes.begin(), bytes.end(), m_bytes.begin());
    }

    /** @brief Copies a 64-byte array. */
    explicit Signature(const std::array<std::byte, 64>& bytes) :
        m_bytes{bytes}
    {
    }

    /** @brief Read-only signature bytes. */
    [[nodiscard]] std::span<const std::byte> span() const noexcept
    {
        return {m_bytes.data(), m_bytes.size()};
    }

    /** @brief Raw 64-byte array for comparisons and serialization. */
    [[nodiscard]] const std::array<std::byte, 64>& bytes() const noexcept
    {
        return m_bytes;
    }

    auto operator<=>(const Signature&) const noexcept = default;

private:
    std::array<std::byte, 64> m_bytes{};
};

} // namespace crypto
