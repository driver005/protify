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

class CryptoService
{
public:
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

    [[nodiscard]] RatchetMessage encrypt(
        SessionId id,
        std::span<const std::byte> plaintext,
        std::span<const std::byte> associated_data = {}
    )
    {
        return m_sessions.get().encrypt(id, plaintext, associated_data);
    }

    [[nodiscard]] std::vector<std::byte> decrypt(
        SessionId id,
        const RatchetMessage& message,
        std::span<const std::byte> associated_data = {}
    )
    {
        return m_sessions.get().decrypt(id, message, associated_data);
    }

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
