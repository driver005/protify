/**
 * @brief Session wrapper pairing a ratchet state with session/peer identifiers.
 *
 * Delegates encrypt/decrypt to `DoubleRatchet`. Not internally synchronized; direct use requires
 * external serialization. `SessionStore` protects calls with its mutex.
 */
export module crypto:crypto_session;

import std;
import :double_ratchet;
import :peer_id;
import :ratchet_message;
import :session_id;

export namespace crypto {

/** @brief Move-only identified ratchet session. */
class CryptoSession
{
public:
    /** @brief Wraps session id, peer id, and initialized ratchet state. */
    CryptoSession(SessionId id, PeerId peer, DoubleRatchet ratchet) :
        m_id{id},
        m_peer{std::move(peer)},
        m_ratchet{std::move(ratchet)}
    {
    }

    CryptoSession(const CryptoSession&) = delete;
    CryptoSession& operator=(const CryptoSession&) = delete;
    CryptoSession(CryptoSession&&) noexcept = default;
    CryptoSession& operator=(CryptoSession&&) noexcept = default;
    ~CryptoSession() = default;

    /** @brief Session identifier. */
    [[nodiscard]] const SessionId& id() const noexcept
    {
        return m_id;
    }

    /** @brief Peer identifier associated with this session. */
    [[nodiscard]] const PeerId& peer() const noexcept
    {
        return m_peer;
    }

    /**
     * @brief Encrypts one message through the underlying ratchet.
     * @param plaintext bytes to encrypt.
     * @param associated_data optional per-message authenticated data.
     * @return Ratchet message.
     */
    [[nodiscard]] RatchetMessage encrypt(
        std::span<const std::byte> plaintext,
        std::span<const std::byte> associated_data = {}
    )
    {
        return m_ratchet.encrypt(plaintext, associated_data);
    }

    /**
     * @brief Decrypts one message through the underlying ratchet.
     * @param message ratchet message.
     * @param associated_data optional per-message authenticated data.
     * @return Plaintext bytes.
     */
    [[nodiscard]] std::vector<std::byte> decrypt(
        const RatchetMessage& message,
        std::span<const std::byte> associated_data = {}
    )
    {
        return m_ratchet.decrypt(message, associated_data);
    }

    /** @brief Zeroizes the underlying ratchet state. */
    void clear() noexcept
    {
        m_ratchet.clear();
    }

private:
    SessionId m_id;
    PeerId m_peer;
    DoubleRatchet m_ratchet;
};

} // namespace crypto
