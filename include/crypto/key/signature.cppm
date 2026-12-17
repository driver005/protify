export module crypto:signature;

import std;
import error;

export namespace crypto {

class Signature
{
public:
    Signature() = default;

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

    explicit Signature(const std::array<std::byte, 64>& bytes) :
        m_bytes{bytes}
    {
    }

    [[nodiscard]] std::span<const std::byte> span() const noexcept
    {
        return {m_bytes.data(), m_bytes.size()};
    }

    [[nodiscard]] const std::array<std::byte, 64>& bytes() const noexcept
    {
        return m_bytes;
    }

    auto operator<=>(const Signature&) const noexcept = default;

private:
    std::array<std::byte, 64> m_bytes{};
};

} // namespace crypto
