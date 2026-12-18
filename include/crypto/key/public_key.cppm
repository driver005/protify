/**
 * @brief 32-byte public key value used for X25519 and Ed25519 public keys.
 *
 * Public keys are copyable and validated for exact 32-byte size on construction. Curve validity is
 * checked where the key is consumed (Ed25519 verification, Ed25519-to-X25519 conversion, or
 * X25519 scalar multiplication).
 */
export module crypto:public_key;

import std;
import error;

export namespace crypto {

/** @brief Fixed 32-byte public key with value ordering. */
class PublicKey
{
public:
    /** @brief Creates an all-zero placeholder key; avoid for live protocol keys. */
    PublicKey() = default;

    /**
     * @brief Copies a 32-byte public key from a span.
     * @throws CryptoError with `ErrorCode::InvalidKey` if input is not 32 bytes.
     */
    explicit PublicKey(std::span<const std::byte> bytes)
    {
        if (bytes.size() != 32) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidKey,
                "public key must be 32 bytes"
            };
        }
        std::copy(bytes.begin(), bytes.end(), m_bytes.begin());
    }

    /** @brief Copies a 32-byte array. */
    explicit PublicKey(const std::array<std::byte, 32>& bytes) :
        m_bytes{bytes}
    {
    }

    /** @brief Read-only key bytes. */
    [[nodiscard]] std::span<const std::byte> span() const noexcept
    {
        return {m_bytes.data(), m_bytes.size()};
    }

    /** @brief Raw 32-byte array for comparisons and serialization. */
    [[nodiscard]] const std::array<std::byte, 32>& bytes() const noexcept
    {
        return m_bytes;
    }

    /** @brief Lexicographic ordering used by skipped-key and permission maps. */
    auto operator<=>(const PublicKey&) const noexcept = default;

private:
    std::array<std::byte, 32> m_bytes{};
};

} // namespace crypto
