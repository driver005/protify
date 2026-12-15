module;

export module serde:support_field_filter;

import std;

export namespace serde::support {

/** @brief Selects declared field names; an empty filter selects all fields. */
class FieldFilter
{
public:
    explicit FieldFilter(std::span<const std::string_view> fields) noexcept :
        m_fields(fields)
    {
    }

    /** @brief Returns true when `name` passes the declared field filter. */
    [[nodiscard]] bool operator()(std::string_view name) const noexcept
    {
        return m_fields.empty() || std::ranges::find(m_fields, name) != m_fields.end();
    }

private:
    std::span<const std::string_view> m_fields{};
};

} // namespace serde::support
