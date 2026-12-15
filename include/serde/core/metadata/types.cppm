module;

export module serde_core:metadata_types;

import std;

export namespace serde {

inline constexpr std::string_view json_content_type{"application/json"};

/** @brief Declared comparison semantics for a database column. */
enum class Collation : std::uint8_t
{
    binary,
    case_insensitive_ascii,
    case_insensitive_unicode,
    database_default,
};

/** @brief Structural NTTP wrapper for string literals. */
template<std::size_t N>
class StringLiteral
{
public:
    /** @brief Copies `source` into inline storage at compile time. */
    consteval StringLiteral(const char (&source)[N]) noexcept
    {
        std::copy_n(source, N, m_value);
    }

    char m_value[N]{};

    /** @brief View excluding the trailing NUL. */
    [[nodiscard]] constexpr std::string_view string_view() const noexcept
    {
        return {m_value, N - 1};
    }

    /** @brief Compares two literals char by char. */
    template<std::size_t M>
    [[nodiscard]] constexpr bool operator==(const StringLiteral<M>& other) const noexcept
    {
        if constexpr (N != M) {
            return false;
        }
        for (std::size_t index = 0; index < N; ++index) {
            if (m_value[index] != other.m_value[index]) {
                return false;
            }
        }
        return true;
    }
};

/** @brief Member-function/data-member traits for described fields. */
template<typename MFP>
class MFPTraits;

template<typename C, typename R>
class MFPTraits<R (C::*)() const>
{
public:
    using class_t = C;
    using value_t = std::remove_cvref_t<R>;
};

template<typename C, typename R>
class MFPTraits<R (C::*)() const noexcept>
{
public:
    using class_t = C;
    using value_t = std::remove_cvref_t<R>;
};

/** @brief Data-member pointers, for reflectors built from public members. */
template<typename C, typename R>
    requires std::is_member_object_pointer_v<R C::*>
class MFPTraits<R C::*>
{
public:
    using class_t = C;
    using value_t = std::remove_cvref_t<R>;
};

} // namespace serde
