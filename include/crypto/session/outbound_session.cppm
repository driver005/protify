/**
 * @brief Result of creating an outbound session: local session id plus initiation payload.
 *
 * The initiation payload is sent to the responder so it can derive the same shared secret and
 * establish its inbound session. The local session is already stored in `SessionStore`.
 */
export module crypto:outbound_session;

import :key_exchange_initiation;
import :session_id;

export namespace crypto {

/** @brief Value object holding an outbound session id and public initiation message. */
class OutboundSession
{
public:
    /** @brief Wraps session id and initiation payload. */
    OutboundSession(SessionId session_id, KeyExchangeInitiation initiation) :
        m_session_id{session_id},
        m_initiation{std::move(initiation)}
    {
    }

    /** @brief Local session identifier to use for subsequent encrypt/decrypt calls. */
    [[nodiscard]] SessionId session_id() const noexcept
    {
        return m_session_id;
    }

    /** @brief Public initiation payload to transmit to the responder. */
    [[nodiscard]] const KeyExchangeInitiation& initiation() const noexcept
    {
        return m_initiation;
    }

private:
    SessionId m_session_id;
    KeyExchangeInitiation m_initiation;
};

} // namespace crypto
