/**
 * @brief 32-byte move-only secret key wrapper.
 *
 * Used for symmetric keys (chain/message/root keys) and secret DH/signing seed material where no
 * public-key half is carried by this type. `clone()` is the only explicit duplication path and is
 * meant for transactional ratchet stages.
 */
export module crypto:secret_key;

import std;
import :secure_bytes;
import :sodium_runtime;

export namespace crypto {

/** @brief 32-byte secret key with zeroizing move/destruction semantics. */
class SecretKey
{
public:
    /** @brief Generates a fresh random 32-byte key. */
    explicit SecretKey(SodiumRuntime& runtime) :
        m_bytes{}
    {
        runtime.random_bytes(m_bytes.span());
    }

    /**
     * @brief Copies a 32-byte key from an input span.
     * @throws CryptoError with `ErrorCode::InvalidKey` if input is not 32 bytes.
     */
    explicit SecretKey(std::span<const std::byte> bytes) :
        m_bytes{bytes}
    {
    }

    SecretKey(const SecretKey&) = delete;
    SecretKey& operator=(const SecretKey&) = delete;
    SecretKey(SecretKey&&) noexcept = default;
    SecretKey& operator=(SecretKey&&) noexcept = default;
    ~SecretKey() = default;

    /** @brief Read-only key bytes. */
    [[nodiscard]] std::span<const std::byte> span() const noexcept
    {
        return m_bytes.span();
    }

    /** @brief Mutable key bytes for primitive output where needed. */
    [[nodiscard]] std::span<std::byte> span() noexcept
    {
        return m_bytes.span();
    }

    /**
     * @brief Explicitly duplicates key material.
     * @return Independent copy of this key.
     */
    [[nodiscard]] SecretKey clone() const
    {
        return SecretKey{m_bytes.span()};
    }

    /** @brief Zeroizes the key material. */
    void clear() noexcept
    {
        m_bytes.clear();
    }

private:
    SecureBytes<32> m_bytes;
};

} // namespace crypto
