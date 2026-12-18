/**
 * @brief High-level orchestration service for creating and using crypto sessions.
 *
 * Outbound flow (`create_outbound_session`):
 * 1. Runs `KeyExchange::initiate` against the remote prekey bundle.
 * 2. Uses the resulting shared secret and identity associated data to initialize the initiator
 *    `DoubleRatchet` (remote signed-prekey public key is the first remote ratchet key).
 * 3. Stores the session in `SessionStore` under the peer id and returns its `SessionId` plus the
 *    public initiation payload to send to the peer.
 *
 * Inbound flow (`accept_inbound_session`):
 * 1. Resolves the selected signed prekey from the local `KeyStore`.
 * 2. Runs `KeyExchange::respond`, which consumes one-time prekey material if present.
 * 3. Initializes the responder `DoubleRatchet` with the local signed-prekey key pair and stores it.
 *
 * `encrypt`/`decrypt`/`reset_session` delegate to `SessionStore`; all ratchet/session state stays
 * inside the injected stores. The runtime, key store, and session store must outlive this service.
 */
export module crypto:crypto_service;

import std;
import error;
import :double_ratchet;
import :key_exchange;
import :key_exchange_initiation;
import :key_exchange_result;
import :key_store;
import :outbound_session;
import :peer_id;
import :pre_key_bundle;
import :ratchet_config;
import :ratchet_message;
import :session_id;
import :session_store;
import :sodium_runtime;

export namespace crypto {

/** @brief High-level service wiring key exchange, key store, and session store. */
class CryptoService
{
public:
    /**
     * @brief Binds the service to injected dependencies and validates ratchet config.
     * @param runtime injected crypto runtime.
     * @param keys local identity/prekey store.
     * @param sessions session registry.
     * @param config ratchet limits copied into new sessions.
     * @throws CryptoError with `InvalidArgument` if config validation fails.
     */
    CryptoService(
        SodiumRuntime& runtime,
        KeyStore& keys,
        SessionStore& sessions,
        RatchetConfig config
    ) :
        m_runtime{runtime},
        m_keys{keys},
        m_sessions{sessions},
        m_config{std::move(config)},
        m_key_exchange{runtime, keys}
    {
        m_config.validate();
    }

    CryptoService(const CryptoService&) = delete;
    CryptoService& operator=(const CryptoService&) = delete;

    /**
     * @brief Creates and stores an outbound initiator session for a remote prekey bundle.
     * @param peer remote peer identifier; replaces any existing session for this peer.
     * @param remote_bundle remote public bundle (signature verified during key exchange).
     * @return Local session id and initiation payload for the responder.
     * @throws CryptoError on key exchange, config, or session-store failures.
     */
    [[nodiscard]] OutboundSession create_outbound_session(
        const PeerId& peer,
        const PreKeyBundle& remote_bundle
    )
    {
        auto output = m_key_exchange.initiate(remote_bundle);
        auto agreement = output.take_agreement();
        const auto associated_data = agreement.associated_data();
        auto shared_secret = agreement.take_shared_secret();
        DoubleRatchet ratchet = DoubleRatchet::initiator(
            m_runtime.get(),
            m_config,
            std::move(shared_secret),
            remote_bundle.signed_pre_key().key(),
            associated_data
        );
        const SessionId session_id = m_sessions.get().insert(
            PeerId{peer.value()},
            std::move(ratchet)
        );
        return OutboundSession{session_id, output.initiation()};
    }

    /**
     * @brief Accepts an inbound initiation and stores a responder session.
     * @param peer initiator peer identifier.
     * @param initiation public initiation payload received from the initiator.
     * @return Newly stored local session id.
     * @throws CryptoError with `KeyNotFound` if signed/one-time prekey is missing, plus key-exchange
     *         or session-store failures.
     */
    [[nodiscard]] SessionId accept_inbound_session(
        const PeerId& peer,
        const KeyExchangeInitiation& initiation
    )
    {
        auto signed_pre_key = m_keys.get().find_signed_prekey(
            initiation.signed_pre_key_id()
        );
        if (!signed_pre_key) {
            throw io::error::crypto::CryptoError{
                io::error::crypto::ErrorCode::KeyNotFound,
                "signed prekey is not available"
            };
        }
        auto result = m_key_exchange.respond(initiation);
        const auto associated_data = result.associated_data();
        auto shared_secret = result.take_shared_secret();
        DoubleRatchet ratchet = DoubleRatchet::responder(
            m_runtime.get(),
            m_config,
            std::move(shared_secret),
            signed_pre_key->key_pair().clone(),
            associated_data
        );
        return m_sessions.get().insert(
            PeerId{peer.value()},
            std::move(ratchet)
        );
    }

    /** @brief Encrypts a message on a stored session (delegates to `SessionStore`). */
    [[nodiscard]] RatchetMessage encrypt(
        SessionId id,
        std::span<const std::byte> plaintext,
        std::span<const std::byte> associated_data = {}
    )
    {
        return m_sessions.get().encrypt(id, plaintext, associated_data);
    }

    /** @brief Decrypts a message on a stored session (delegates to `SessionStore`). */
    [[nodiscard]] std::vector<std::byte> decrypt(
        SessionId id,
        const RatchetMessage& message,
        std::span<const std::byte> associated_data = {}
    )
    {
        return m_sessions.get().decrypt(id, message, associated_data);
    }

    /** @brief Removes a session and zeroizes its ratchet state. */
    void reset_session(SessionId id) noexcept
    {
        m_sessions.get().remove(id);
    }

private:
    std::reference_wrapper<SodiumRuntime> m_runtime;
    std::reference_wrapper<KeyStore> m_keys;
    std::reference_wrapper<SessionStore> m_sessions;
    RatchetConfig m_config;
    KeyExchange m_key_exchange;
};

} // namespace crypto
