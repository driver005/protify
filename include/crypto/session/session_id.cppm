/**
 * @brief Value identifier for a crypto session stored in `SessionStore`.
 *
 * Allocated monotonically by `SessionStore`; `0` is never handed out and indicates id exhaustion
 * in internal allocation state.
 */
export module crypto:session_id;

import std;

export namespace crypto {

/** @brief Comparable 64-bit session identifier wrapper. */
class SessionId
{
public:
    /** @brief Wraps a numeric session id. */
    explicit SessionId(std::uint64_t value) :
        m_value{value}
    {
    }

    /** @brief Raw numeric id. */
    [[nodiscard]] std::uint64_t value() const noexcept
    {
        return m_value;
    }

    auto operator<=>(const SessionId&) const noexcept = default;

private:
    std::uint64_t m_value;
};

} // namespace crypto
