/**
 * @brief Opaque peer identifier used by `SessionStore` to map one active session per peer.
 */
export module crypto:peer_id;

import std;

export namespace crypto {

/** @brief Comparable string-backed peer identifier wrapper. */
class PeerId
{
public:
    /** @brief Wraps a peer name or external identifier string. */
    explicit PeerId(std::string value) :
        m_value{std::move(value)}
    {
    }

    /** @brief Stored peer identifier string. */
    [[nodiscard]] const std::string& value() const noexcept
    {
        return m_value;
    }

    auto operator<=>(const PeerId&) const noexcept = default;

private:
    std::string m_value;
};

} // namespace crypto
