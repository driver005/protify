export module crypto:session_id;

import std;

export namespace crypto {

class SessionId
{
public:
    explicit SessionId(std::uint64_t value) :
        m_value{value}
    {
    }

    [[nodiscard]] std::uint64_t value() const noexcept
    {
        return m_value;
    }

    auto operator<=>(const SessionId&) const noexcept = default;

private:
    std::uint64_t m_value;
};

} // namespace crypto
