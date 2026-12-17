export module crypto:crypto_session;

import std;
import :double_ratchet;
import :peer_id;
import :ratchet_message;
import :session_id;

export namespace crypto {

class CryptoSession
{
public:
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

    [[nodiscard]] const SessionId& id() const noexcept
    {
        return m_id;
    }

    [[nodiscard]] const PeerId& peer() const noexcept
    {
        return m_peer;
    }

    [[nodiscard]] RatchetMessage encrypt(
        std::span<const std::byte> plaintext,
        std::span<const std::byte> associated_data = {}
    )
    {
        return m_ratchet.encrypt(plaintext, associated_data);
    }

    [[nodiscard]] std::vector<std::byte> decrypt(
        const RatchetMessage& message,
        std::span<const std::byte> associated_data = {}
    )
    {
        return m_ratchet.decrypt(message, associated_data);
    }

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
