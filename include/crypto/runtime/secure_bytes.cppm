/**
 * @brief Fixed-size secret byte buffer with automatic zeroization.
 *
 * `SecureBytes<N>` is intentionally non-copyable. Moving transfers ownership and immediately
 * clears the source buffer, so a secret exists in one live buffer at a time. Explicit duplication
 * for transactional operations uses higher-level `clone()` methods.
 *
 * The destructor and `clear()` call `sodium_memzero`; all derived key types rely on this behavior.
 */
module;

#include <sodium.h>

export module crypto:secure_bytes;

import std;
import error;

export namespace crypto {

/**
 * @brief Move-only buffer of `N` secret bytes erased with sodium_memzero.
 * @tparam N exact number of bytes held.
 */
template<std::size_t N>
class SecureBytes
{
public:
    /** @brief Creates an all-zero buffer. */
    SecureBytes() = default;

    SecureBytes(const SecureBytes&) = delete;
    SecureBytes& operator=(const SecureBytes&) = delete;

    /**
     * @brief Moves bytes from `other` and zeroizes `other`.
     * @param other source buffer, left as all zeros.
     */
    SecureBytes(SecureBytes&& other) noexcept :
        m_bytes{other.m_bytes}
    {
        other.clear();
    }

    /**
     * @brief Clears this buffer, moves bytes from `other`, and zeroizes `other`.
     * @param other source buffer, left as all zeros.
     * @return `*this`.
     */
    SecureBytes& operator=(SecureBytes&& other) noexcept
    {
        if (this != &other) {
            clear();
            m_bytes = other.m_bytes;
            other.clear();
        }
        return *this;
    }

    /** @brief Zeroizes the buffer. */
    ~SecureBytes() noexcept
    {
        clear();
    }

    /**
     * @brief Copies exactly `N` bytes into the buffer.
     * @param bytes input span.
     * @throws CryptoError with `ErrorCode::InvalidKey` if `bytes.size() != N`.
     */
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

    /** @brief Read-only view over the bytes. */
    [[nodiscard]] std::span<const std::byte> span() const noexcept
    {
        return {m_bytes.data(), m_bytes.size()};
    }

    /** @brief Mutable view used by RNG and primitive output functions. */
    [[nodiscard]] std::span<std::byte> span() noexcept
    {
        return {m_bytes.data(), m_bytes.size()};
    }

    /** @brief Const byte pointer. */
    [[nodiscard]] const std::byte* data() const noexcept
    {
        return m_bytes.data();
    }

    /** @brief Mutable byte pointer. */
    [[nodiscard]] std::byte* data() noexcept
    {
        return m_bytes.data();
    }

    /** @brief Number of bytes stored. */
    [[nodiscard]] static constexpr std::size_t size() noexcept
    {
        return N;
    }

    /** @brief Overwrites the buffer with zeros using `sodium_memzero`. */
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
