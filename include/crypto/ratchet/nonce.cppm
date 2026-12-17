export module crypto:nonce;

import std;
import error;

export namespace crypto {

class Nonce
{
public:
    Nonce() = default;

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

    explicit Nonce(const std::array<std::byte, 24>& bytes) :
        m_bytes{bytes}
    {
    }

    [[nodiscard]] std::span<const std::byte> span() const noexcept
    {
        return {m_bytes.data(), m_bytes.size()};
    }

    [[nodiscard]] const std::array<std::byte, 24>& bytes() const noexcept
    {
        return m_bytes;
    }

private:
    std::array<std::byte, 24> m_bytes{};
};

} // namespace crypto
