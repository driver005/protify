export module interfaces:io_header;

import std;
import :consts;
import :io_types;

export namespace interfaces::io {

template<bool IsStatic = false>
class HeaderField
{
public:
    /**
     * @brief Default ctor: empty name, empty value, maximum potential.
     */
    HeaderField() :
        m_name{}
    {
    }

    /**
     * @brief Builds a static field from an interned token; the name is fixed for good.
     * @param name_token the interned header name token.
     * @param value the header value.
     */
    HeaderField(types::Token name_token, std::string_view value)
        requires IsStatic
        :
        m_name{name_token},
        m_value{value}
    {
    }

    /**
     * @brief Builds a dynamic field from a free-form string name.
     * @param name the header name; must not be empty.
     * @param value the header value.
     * @throws std::runtime_error if `name` is empty.
     */
    HeaderField(std::string_view name, std::string_view value)
        requires(!IsStatic)
        :
        m_name{std::string(name)},
        m_value{value}
    {
        if (name.empty()) {
            throw std::runtime_error("Empty name");
        }
    }

    // Accessors
    /**
     * @brief Returns the stored name: a `Token` when static, a `std::string` when dynamic.
     * @return the name in whichever type this instantiation stores.
     */
    [[nodiscard]] const auto& get_name() const noexcept
    {
        return m_name;
    }

    /**
     * @brief Returns the stored value.
     * @return the value string.
     */
    [[nodiscard]] const std::string& get_value() const noexcept
    {
        return m_value;
    }

    // Logic for name size
    /**
     * @brief Estimates resident bytes for cache sizing, not wire size.
     * @return name cost, value size, and per-entry overhead.
     */
    [[nodiscard]] std::size_t size() const noexcept
    {
        // Static fields carry a fixed-size Token for the name, dynamic fields carry the whole
        // string — name cost differs between the two branches, value + overhead stays the same.
        if constexpr (IsStatic) {
            return sizeof(types::Token) + m_value.size() + consts::ENTRY_OVERHEAD;
        } else {
            return m_name.size() + m_value.size() + consts::ENTRY_OVERHEAD;
        }
    }

    /**
     * @brief Whether the value is empty.
     * @return true if nothing is stored in the value.
     */
    [[nodiscard]] bool is_empty() const noexcept
    {
        return m_value.empty();
    }

    // Setters (Only for dynamic version)
    /**
     * @brief Overwrites the name; dynamic flavour only, a token is fixed at construction.
     * @param name the new name; must not be empty.
     * @throws std::runtime_error if `name` is empty.
     */
    void set_name(std::string name)
        requires(!IsStatic)
    {
        if (name.empty()) {
            throw std::runtime_error("Empty name");
        }
        m_name = std::move(name);
    }

    /**
     * @brief Overwrites the value; empty is allowed, no questions asked.
     * @param value the new value.
     */
    void set_value(std::string value)
    {
        m_value = std::move(value);
    }

    /**
     * @brief Compares name and value; both must match, no partial credit.
     * @param other the field to compare against.
     * @return true if both fields are equal.
     */
    bool operator==(const HeaderField& other) const noexcept
    {
        return m_name == other.m_name && m_value == other.m_value;
    };

private:
    std::conditional_t<IsStatic, types::Token, std::string> m_name;
    std::string m_value;
};

// Export a common type for header entries, which can be either static or dynamic
using HeaderEntry =
    std::variant<std::shared_ptr<HeaderField<true>>, std::shared_ptr<HeaderField<false>>>;

} // namespace interfaces::io
