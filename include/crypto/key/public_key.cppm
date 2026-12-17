export module crypto:public_key;

import std;
import error;

export namespace crypto {

class PublicKey
{
public:
    PublicKey() = default;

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

    explicit PublicKey(const std::array<std::byte, 32>& bytes) :
        m_bytes{bytes}
    {
    }

    [[nodiscard]] std::span<const std::byte> span() const noexcept
    {
        return {m_bytes.data(), m_bytes.size()};
    }

    [[nodiscard]] const std::array<std::byte, 32>& bytes() const noexcept
    {
        return m_bytes;
    }

    auto operator<=>(const PublicKey&) const noexcept = default;

private:
    std::array<std::byte, 32> m_bytes{};
};

} // namespace crypto
