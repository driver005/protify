/**
 * @brief Combined initiator output: public initiation to send and private agreement result.
 *
 * The initiation message is delivered to the responder; the agreement result stays local and feeds
 * `DoubleRatchet::initiator`. This type is move-only because it owns the shared secret.
 */
export module crypto:key_exchange_initiator_output;

import :key_exchange_initiation;
import :key_exchange_result;

export namespace crypto {

/** @brief Move-only pair of outbound initiation payload and local agreement result. */
class KeyExchangeInitiatorOutput
{
public:
    /** @brief Wraps initiation and local agreement result. */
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

    /** @brief Public initiation payload to transmit to the responder. */
    [[nodiscard]] const KeyExchangeInitiation& initiation() const noexcept
    {
        return m_initiation;
    }

    /** @brief Moves out the local agreement result. */
    [[nodiscard]] KeyExchangeResult take_agreement() noexcept
    {
        return std::move(m_agreement);
    }

private:
    KeyExchangeInitiation m_initiation;
    KeyExchangeResult m_agreement;
};

} // namespace crypto
