module;

#include <sodium.h>

export module crypto:secure_bytes;

import std;
import error;

export namespace crypto {

template<std::size_t N>
class SecureBytes
{
public:
    SecureBytes() = default;
    SecureBytes(const SecureBytes&) = delete;
    SecureBytes& operator=(const SecureBytes&) = delete;

    SecureBytes(SecureBytes&& other) noexcept :
        m_bytes{other.m_bytes}
    {
        other.clear();
    }

    SecureBytes& operator=(SecureBytes&& other) noexcept
    {
        if (this != &other) {
            clear();
            m_bytes = other.m_bytes;
            other.clear();
        }
        return *this;
    }

    ~SecureBytes() noexcept
    {
        clear();
    }

    explicit SecureBytes(std::span<const std::byte> bytes)
    {
        if (bytes.size() != N) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InvalidKey,
                "secure byte buffer has the wrong size"
            };
        }
        std::copy(bytes.begin(), bytes.end(), m_bytes.begin());
    }

    [[nodiscard]] std::span<const std::byte> span() const noexcept
    {
        return {m_bytes.data(), m_bytes.size()};
    }

    [[nodiscard]] std::span<std::byte> span() noexcept
    {
        return {m_bytes.data(), m_bytes.size()};
    }

    [[nodiscard]] const std::byte* data() const noexcept
    {
        return m_bytes.data();
    }

    [[nodiscard]] std::byte* data() noexcept
    {
        return m_bytes.data();
    }

    [[nodiscard]] static constexpr std::size_t size() noexcept
    {
        return N;
    }

    void clear() noexcept
    {
        if (!m_bytes.empty()) {
            sodium_memzero(m_bytes.data(), m_bytes.size());
        }
    }

private:
    std::array<std::byte, N> m_bytes{};
};

} // namespace crypto
