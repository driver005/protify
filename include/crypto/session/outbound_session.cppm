export module crypto:outbound_session;

import :key_exchange_initiation;
import :session_id;

export namespace crypto {

class OutboundSession
{
public:
    OutboundSession(SessionId session_id, KeyExchangeInitiation initiation) :
        m_session_id{session_id},
        m_initiation{std::move(initiation)}
    {
    }

    [[nodiscard]] SessionId session_id() const noexcept
    {
        return m_session_id;
    }

    [[nodiscard]] const KeyExchangeInitiation& initiation() const noexcept
    {
        return m_initiation;
    }

private:
    SessionId m_session_id;
    KeyExchangeInitiation m_initiation;
};

} // namespace crypto
