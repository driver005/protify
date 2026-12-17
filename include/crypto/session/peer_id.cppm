export module crypto:peer_id;

import std;

export namespace crypto {

class PeerId
{
public:
    explicit PeerId(std::string value) :
        m_value{std::move(value)}
    {
    }

    [[nodiscard]] const std::string& value() const noexcept
    {
        return m_value;
    }

    auto operator<=>(const PeerId&) const noexcept = default;

private:
    std::string m_value;
};

} // namespace crypto
