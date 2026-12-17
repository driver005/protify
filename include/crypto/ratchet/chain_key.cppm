export module crypto:chain_key;

import std;
import error;
import :secret_key;
import :sodium_runtime;

export namespace crypto {

class ChainKey
{
public:
    ChainKey(SodiumRuntime& runtime, SecretKey chain_key) :
        m_runtime{runtime},
        m_chain_key{std::move(chain_key)}
    {
        precompute_next();
    }

    ChainKey(const ChainKey&) = delete;
    ChainKey& operator=(const ChainKey&) = delete;
    ChainKey(ChainKey&&) noexcept = default;
    ChainKey& operator=(ChainKey&&) noexcept = default;
    ~ChainKey() = default;

    [[nodiscard]] const SecretKey& next_message_key() const
    {
        if (!m_next_message_key) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InternalError,
                "chain key has no precomputed message key"
            };
        }
        return *m_next_message_key;
    }

    [[nodiscard]] SecretKey advance()
    {
        if (!m_next_message_key || !m_next_chain_key) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::InternalError,
                "chain key has no precomputed next state"
            };
        }
        SecretKey message_key = std::move(*m_next_message_key);
        m_next_message_key.reset();
        m_chain_key = std::move(*m_next_chain_key);
        m_next_chain_key.reset();
        precompute_next();
        return message_key;
    }

    [[nodiscard]] ChainKey clone() const
    {
        return ChainKey{m_runtime.get(), m_chain_key.clone()};
    }

    void clear() noexcept
    {
        m_next_message_key.reset();
        m_next_chain_key.reset();
        m_chain_key.clear();
    }

private:
    void precompute_next()
    {
        auto& runtime = m_runtime.get();
        m_next_message_key.reset();
        m_next_chain_key.reset();

        const std::array<std::byte, 1> message_info{std::byte{0x01}};
        std::array<std::byte, 32> message_bytes{};
        runtime.hmac_sha256(m_chain_key.span(), message_info, message_bytes);
        m_next_message_key.emplace(std::span<const std::byte>{message_bytes});
        runtime.zeroize(message_bytes);

        const std::array<std::byte, 1> chain_info{std::byte{0x02}};
        std::array<std::byte, 32> chain_bytes{};
        runtime.hmac_sha256(m_chain_key.span(), chain_info, chain_bytes);
        m_next_chain_key.emplace(std::span<const std::byte>{chain_bytes});
        runtime.zeroize(chain_bytes);
    }

    std::reference_wrapper<SodiumRuntime> m_runtime;
    SecretKey m_chain_key;
    std::optional<SecretKey> m_next_message_key;
    std::optional<SecretKey> m_next_chain_key;
};

} // namespace crypto
