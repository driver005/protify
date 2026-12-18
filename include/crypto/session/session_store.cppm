/**
 * @brief Thread-safe session registry with one active session per peer.
 *
 * - `insert()` replaces any previous session for the same peer and enforces `max_sessions`.
 * - Session ids are allocated monotonically; `0` is reserved for exhaustion and checked.
 * - `encrypt()`/`decrypt()` look up by session id and serialize operations under one mutex.
 * - `remove()`/`clear()` erase sessions, zeroizing ratchet state through destructors.
 * - `find_for_peer()` returns the active session id for a peer, if any.
 *
 * The store keeps references to the injected `SodiumRuntime` and `RatchetConfig`; the runtime must
 * outlive the store.
 */
export module crypto:session_store;

import std;
import error;
import :crypto_session;
import :double_ratchet;
import :peer_id;
import :ratchet_config;
import :ratchet_message;
import :session_id;
import :sodium_runtime;

export namespace crypto {

/** @brief Mutex-protected peer/session registry. */
class SessionStore
{
public:
    /**
     * @brief Creates an empty session store.
     * @param runtime injected crypto runtime.
     * @param ratchet_config per-session ratchet configuration (validated on construction).
     * @param max_sessions maximum concurrently stored sessions.
     * @throws CryptoError with `InvalidArgument` if config validation fails.
     */
    SessionStore(
        SodiumRuntime& runtime,
        RatchetConfig ratchet_config,
        std::size_t max_sessions = 1'024
    ) :
        m_runtime{runtime},
        m_config{std::move(ratchet_config)},
        m_max_sessions{max_sessions}
    {
        m_config.validate();
    }

    SessionStore(const SessionStore&) = delete;
    SessionStore& operator=(const SessionStore&) = delete;

    /**
     * @brief Inserts a session, replacing any existing session for the same peer.
     * @param peer peer identifier.
     * @param ratchet initialized ratchet state moved into the store.
     * @return Newly allocated session id.
     * @throws CryptoError with `SessionLimitReached` if capacity is reached for a new peer, or
     *         `SessionIdOverflow` if the id space is exhausted.
     */
    [[nodiscard]] SessionId insert(PeerId peer, DoubleRatchet ratchet)
    {
        std::lock_guard lock{m_mutex};
        const auto existing_peer = m_peer_sessions.find(peer);
        if (existing_peer != m_peer_sessions.end()) {
            m_sessions.erase(existing_peer->second);
            m_peer_sessions.erase(existing_peer);
        }
        if (m_sessions.size() >= m_max_sessions) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::SessionLimitReached,
                "session limit reached"
            };
        }
        if (m_next_session_id == 0) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::SessionIdOverflow,
                "session id space is exhausted"
            };
        }
        const SessionId id{m_next_session_id};
        if (m_next_session_id == std::numeric_limits<std::uint64_t>::max()) {
            m_next_session_id = 0;
        } else {
            ++m_next_session_id;
        }
        m_sessions.emplace(id, CryptoSession{id, peer, std::move(ratchet)});
        m_peer_sessions.emplace(std::move(peer), id);
        return id;
    }

    /**
     * @brief Encrypts a message on an existing session.
     * @throws CryptoError with `SessionNotFound` if id is unknown.
     */
    [[nodiscard]] RatchetMessage encrypt(
        SessionId id,
        std::span<const std::byte> plaintext,
        std::span<const std::byte> associated_data = {}
    )
    {
        std::lock_guard lock{m_mutex};
        const auto it = m_sessions.find(id);
        if (it == m_sessions.end()) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::SessionNotFound,
                "session not found"
            };
        }
        return it->second.encrypt(plaintext, associated_data);
    }

    /**
     * @brief Decrypts a message on an existing session.
     * @throws CryptoError with `SessionNotFound` if id is unknown or ratchet errors.
     */
    [[nodiscard]] std::vector<std::byte> decrypt(
        SessionId id,
        const RatchetMessage& message,
        std::span<const std::byte> associated_data = {}
    )
    {
        std::lock_guard lock{m_mutex};
        const auto it = m_sessions.find(id);
        if (it == m_sessions.end()) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::SessionNotFound,
                "session not found"
            };
        }
        return it->second.decrypt(message, associated_data);
    }

    /** @brief Finds the active session id for a peer, if present. */
    [[nodiscard]] std::optional<SessionId> find_for_peer(const PeerId& peer) const
    {
        std::lock_guard lock{m_mutex};
        const auto it = m_peer_sessions.find(peer);
        if (it == m_peer_sessions.end()) {
            return std::nullopt;
        }
        return it->second;
    }

    /** @brief Removes a session and any peer index entry pointing to it, zeroizing state. */
    void remove(SessionId id) noexcept
    {
        std::lock_guard lock{m_mutex};
        m_sessions.erase(id);
        for (auto it = m_peer_sessions.begin(); it != m_peer_sessions.end();) {
            if (it->second == id) {
                it = m_peer_sessions.erase(it);
            } else {
                ++it;
            }
        }
    }

    /** @brief Removes all sessions, resets session id allocation, and zeroizes state. */
    void clear() noexcept
    {
        std::lock_guard lock{m_mutex};
        m_sessions.clear();
        m_peer_sessions.clear();
        m_next_session_id = 1;
    }

    /** @brief Current number of stored sessions. */
    [[nodiscard]] std::size_t size() const noexcept
    {
        std::lock_guard lock{m_mutex};
        return m_sessions.size();
    }

private:
    std::reference_wrapper<SodiumRuntime> m_runtime;
    RatchetConfig m_config;
    std::size_t m_max_sessions;
    std::uint64_t m_next_session_id{1};
    std::map<SessionId, CryptoSession> m_sessions;
    std::map<PeerId, SessionId> m_peer_sessions;
    mutable std::mutex m_mutex;
};

} // namespace crypto
