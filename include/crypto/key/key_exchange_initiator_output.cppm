export module crypto:key_exchange_initiator_output;

import :key_exchange_initiation;
import :key_exchange_result;

export namespace crypto {

class KeyExchangeInitiatorOutput
{
public:
    KeyExchangeInitiatorOutput(
        KeyExchangeInitiation initiation,
        KeyExchangeResult agreement
    ) :
        m_initiation{std::move(initiation)},
        m_agreement{std::move(agreement)}
    {
    }

    KeyExchangeInitiatorOutput(const KeyExchangeInitiatorOutput&) = delete;
    KeyExchangeInitiatorOutput& operator=(const KeyExchangeInitiatorOutput&) = delete;
    KeyExchangeInitiatorOutput(KeyExchangeInitiatorOutput&&) noexcept = default;
    KeyExchangeInitiatorOutput& operator=(KeyExchangeInitiatorOutput&&) noexcept = default;
    ~KeyExchangeInitiatorOutput() = default;

    [[nodiscard]] const KeyExchangeInitiation& initiation() const noexcept
    {
        return m_initiation;
    }

    [[nodiscard]] KeyExchangeResult take_agreement() noexcept
    {
        return std::move(m_agreement);
    }

private:
    KeyExchangeInitiation m_initiation;
    KeyExchangeResult m_agreement;
};

} // namespace crypto
