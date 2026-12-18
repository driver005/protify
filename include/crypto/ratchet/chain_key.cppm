/**
 * @brief Symmetric chain key with one-step precomputed lookahead.
 *
 * Chain evolution uses HMAC-SHA256:
 * - message key = HMAC(chain_key, byte `0x01`)
 * - next chain key = HMAC(chain_key, byte `0x02`)
 *
 * `next_message_key()` exposes the cached lookahead message key without advancing state.
 * `advance()` consumes the cached message key, replaces the chain key with the cached next chain
 * key, and immediately precomputes the following pair. Callers that need rollback operate on a
 * `clone()` and only swap the clone into live state after successful AEAD authentication.
 */
export module crypto:chain_key;

import std;
import error;
import :secret_key;
import :sodium_runtime;

export namespace crypto {

/** @brief HMAC-SHA256 sending/receiving chain with precomputed next message key. */
class ChainKey
{
public:
    /**
     * @brief Creates a chain from a 32-byte chain key and precomputes its next pair.
     * @param runtime injected crypto runtime.
     * @param chain_key initial chain key moved into the state.
     */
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

    /**
     * @brief Returns the precomputed next message key without advancing.
     * @throws CryptoError with `InternalError` if called on a cleared chain.
     */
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

    /**
     * @brief Consumes cached message key, advances chain, and precomputes following pair.
     * @return Message key for the current position.
     * @throws CryptoError with `InternalError` if cached state is missing.
     */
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

    /**
     * @brief Explicitly duplicates chain state for transactional ratchet operations.
     * @return Independent chain with secret state cloned and lookahead recomputed deterministically.
     */
    [[nodiscard]] ChainKey clone() const
    {
        return ChainKey{m_runtime.get(), m_chain_key.clone()};
    }

    /** @brief Zeroizes current chain key and cached lookahead keys. */
    void clear() noexcept
    {
        m_next_message_key.reset();
        m_next_chain_key.reset();
        m_chain_key.clear();
    }

private:
    /** @brief Computes and caches next message key and next chain key via HMAC-SHA256. */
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
