export module crypto:secret_key;

import std;
import :secure_bytes;
import :sodium_runtime;

export namespace crypto {

class SecretKey
{
public:
    explicit SecretKey(SodiumRuntime& runtime) :
        m_bytes{}
    {
        runtime.random_bytes(m_bytes.span());
    }

    explicit SecretKey(std::span<const std::byte> bytes) :
        m_bytes{bytes}
    {
    }

    SecretKey(const SecretKey&) = delete;
    SecretKey& operator=(const SecretKey&) = delete;
    SecretKey(SecretKey&&) noexcept = default;
    SecretKey& operator=(SecretKey&&) noexcept = default;
    ~SecretKey() = default;

    [[nodiscard]] std::span<const std::byte> span() const noexcept
    {
        return m_bytes.span();
    }

    [[nodiscard]] std::span<std::byte> span() noexcept
    {
        return m_bytes.span();
    }

    [[nodiscard]] SecretKey clone() const
    {
        return SecretKey{m_bytes.span()};
    }

    void clear() noexcept
    {
        m_bytes.clear();
    }

private:
    SecureBytes<32> m_bytes;
};

} // namespace crypto
