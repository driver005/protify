module;

#include <regex>
#include <rfl.hpp>
#include <rfl/to_generic.hpp>

export module serde:support;

import std;
import serde_core;
import serde_model;
import serde_types;
import :serde_facade;
import :error;

export namespace serde::support {

/** @brief Unwraps optional/container/pointer element types to the reflected value type. */
template<class V>
struct FieldValue
{
    using type = std::remove_cvref_t<V>;
};

template<class V>
    requires requires { typename std::remove_cvref_t<V>::value_type; }
struct FieldValue<V>
{
    using type = typename FieldValue<typename std::remove_cvref_t<V>::value_type>::type;
};

template<class V>
    requires(!requires { typename std::remove_cvref_t<V>::value_type; }) &&
            requires { typename std::remove_cvref_t<V>::element_type; }
struct FieldValue<V>
{
    using type = typename FieldValue<typename std::remove_cvref_t<V>::element_type>::type;
};

template<class Field, class Other, bool WantMany>
[[nodiscard]] consteval bool field_matches()
{
    using value_type = typename Field::ValueType;
    using inner_type = typename FieldValue<value_type>::type;
    constexpr bool is_other = std::same_as<std::remove_cvref_t<inner_type>, Other>;
    constexpr bool is_many = std::ranges::range<value_type> &&
                             !std::same_as<std::remove_cvref_t<value_type>, std::string>;
    return is_other && (is_many == WantMany);
}

/** @brief Counts single-valued and multi-valued references from `Side` to `Other`. */
template<class Side, class Other>
struct FieldCounts
{
    template<bool WantMany>
    [[nodiscard]] static consteval std::size_t count()
    {
        using fields_type = decltype(serde::Serializable<Side>::fields());
        return []<std::size_t... I>(std::index_sequence<I...>)
        {
            return (
                std::size_t{0} + ... +
                (field_matches<std::tuple_element_t<I, fields_type>, Other, WantMany>()
                     ? std::size_t{1}
                     : std::size_t{0})
            );
        }(std::make_index_sequence<std::tuple_size_v<fields_type>>{});
    }

    static constexpr std::size_t single = count<false>();
    static constexpr std::size_t many = count<true>();
};

template<class Fields, std::size_t... I>
auto field_types_of(std::index_sequence<I...>)
    -> std::tuple<typename std::tuple_element_t<I, Fields>::ValueType...>;

/** @brief Detects a model-owned `validate()` returning something bool-testable. */
template<class T>
concept IHasValidate = requires(const T& value) {
    { value.validate() } -> std::convertible_to<bool>;
};

/** @brief Selects declared field names; an empty filter selects all fields. */
class FieldFilter
{
public:
    explicit FieldFilter(std::span<const std::string_view> fields) noexcept :
        m_fields(fields)
    {
    }

    [[nodiscard]] bool operator()(std::string_view name) const noexcept
    {
        return m_fields.empty() || std::ranges::find(m_fields, name) != m_fields.end();
    }

private:
    std::span<const std::string_view> m_fields{};
};

/** @brief `required` rule: optionals must be engaged, pointers non-null, others pass. */
template<class V>
[[nodiscard]] constexpr bool is_present(const V& value)
{
    if constexpr (requires { value.has_value(); }) {
        return value.has_value();
    } else if constexpr (std::is_pointer_v<V>) {
        return value != nullptr;
    } else {
        (void)value;
        return true;
    }
}

/** @brief `non_empty` rule: containers/optionals must hold something; scalars pass. */
template<class V>
[[nodiscard]] constexpr bool is_empty(const V& value)
{
    if constexpr (requires { value.empty(); }) {
        return value.empty();
    } else if constexpr (requires { value.has_value(); }) {
        return !value.has_value();
    } else {
        (void)value;
        return false;
    }
}

/**
 * @brief `pattern` rule: string-like values must fully match the configured regex.
 * @note Non-string fields pass; a malformed pattern fails validation, never throws.
 */
template<class V>
[[nodiscard]] bool matches_pattern(std::string_view pattern, const V& value)
{
    if constexpr (requires { value.has_value(); }) {
        if (!value.has_value()) {
            return true;
        }
        return matches_pattern(pattern, *value);
    } else if constexpr (std::convertible_to<V, std::string_view>) {
        if (pattern.empty()) {
            return true;
        }
        try {
            const std::regex expression{std::string{pattern}, std::regex::ECMAScript};
            return std::regex_match(std::string{std::string_view{value}}, expression);
        } catch (const std::regex_error&) {
            return false;
        }
    } else {
        (void)pattern;
        (void)value;
        return true;
    }
}

/** @brief Effective wire key for a field: the override when set, else its name. */
template<class Fd>
[[nodiscard]] std::string_view wire_key()
{
    const std::string_view override_name = Fd::options.m_wire_name;
    return override_name.empty() ? Fd::name.string_view() : override_name;
}

/** @brief Appends one selected field to the wire object. */
template<class Fd, class T>
void append_field(
    serde::Value::Object& document,
    const T& object,
    const FieldFilter& wanted,
    std::optional<WireOp> op
)
{
    if (!wanted(Fd::name.string_view())) {
        return;
    }
    if (op.has_value() && !serde::WireOps::enabled<Fd>(*op)) {
        return;
    }
    // Keep normalize -> FieldConverter -> rfl::to_generic in one full-expression:
    // getters may return temporaries.
    auto converted =
        FieldConverter<std::remove_cvref_t<decltype(serde::FieldAccess::value<Fd>(object))>>::
            to_rfl(serde::FieldAccess::value<Fd>(object));
    document.insert(std::string{wire_key<Fd>()}, serde::Value{rfl::to_generic(converted)});
}

/** @brief Appends every field selected by `fields` and `op` to the wire object. */
template<class T>
void append_fields(
    serde::Value::Object& document,
    const T& object,
    std::span<const std::string_view> fields,
    std::optional<WireOp> op
)
{
    const FieldFilter wanted{fields};
    std::apply(
        [&](const auto&... field)
        {
            (append_field<std::remove_cvref_t<decltype(field)>>(document, object, wanted, op), ...);
        },
        serde::Serializable<T>::fields()
    );
}

/** @brief Builds a validation error with the stable wire kind. */
[[nodiscard]] inline error::AppError validation_error(std::string message)
{
    return error::AppErrorBuilder{}(serde::AppErrorKind::VALIDATION_FAILED, std::move(message));
}

/** @brief Builds the empty-request error. */
[[nodiscard]] inline error::AppError empty_request_error()
{
    return error::AppErrorBuilder{}(serde::AppErrorKind::EMPTY_REQUEST, "empty request");
}

/** @brief Builds an invalid-body error from a decode failure. */
[[nodiscard]] inline error::AppError invalid_json_error(std::string message)
{
    return error::AppErrorBuilder{}(serde::AppErrorKind::INVALID_JSON, std::move(message));
}

/** @brief Runs one field's configured validation rules in declaration order. */
template<class Fd, class V>
[[nodiscard]] std::optional<error::AppError> validate_field(const V& value)
{
    const std::string name{wire_key<Fd>()};
    if (Fd::options.m_required && !is_present(value)) {
        return validation_error(std::format("required field '{}' is missing", name));
    }
    if (Fd::options.m_non_empty && is_empty(value)) {
        return validation_error(std::format("field '{}' must not be empty", name));
    }
    if (!Fd::options.m_pattern.empty() && !matches_pattern(Fd::options.m_pattern.view(), value)) {
        return validation_error(std::format("field '{}' failed pattern validation", name));
    }
    if (Fd::options.m_validator != nullptr &&
        !Fd::options.m_validator(static_cast<const void*>(std::addressof(value)))) {
        return validation_error(std::format("field '{}' failed validation", name));
    }
    return std::nullopt;
}

/** @brief Records the first field validation failure, if any. */
template<class Fd, class T>
void check_field(std::optional<error::AppError>& failure, const T& object)
{
    if (!failure) {
        failure = validate_field<Fd>(serde::FieldAccess::value<Fd>(object));
    }
}

/** @brief Validates every field of `object` in declaration order. */
template<class T>
[[nodiscard]] std::expected<void, error::AppError> validate_fields(const T& object)
{
    std::optional<error::AppError> failure{};
    std::apply(
        [&](const auto&... field)
        {
            (check_field<std::remove_cvref_t<decltype(field)>>(failure, object), ...);
        },
        serde::Serializable<T>::fields()
    );
    if (failure) {
        return std::unexpected{std::move(*failure)};
    }
    return {};
}

/** @brief Runs model-level and field-level validation for `object`. */
template<class T>
[[nodiscard]] std::expected<void, error::AppError> validate_model(const T& object)
{
    if constexpr (IHasValidate<T>) {
        if (!object.validate()) {
            return std::unexpected{validation_error("validation failed")};
        }
    }
    return validate_fields(object);
}

/** @brief Returns `type` when set, otherwise the serializer's default content type. */
[[nodiscard]] inline std::string_view
content_type_or_default(std::string_view type, std::string_view fallback) noexcept
{
    return type.empty() ? fallback : type;
}

/** @brief Copies text into transport bytes. */
[[nodiscard]] inline std::vector<std::byte> as_bytes(std::string_view text)
{
    std::vector<std::byte> bytes(text.size());
    std::ranges::transform(
        text,
        bytes.begin(),
        [](char character) noexcept
        {
            return static_cast<std::byte>(character);
        }
    );
    return bytes;
}

/** @brief Copies transport bytes into text. */
[[nodiscard]] inline std::string as_text(std::span<const std::byte> bytes)
{
    std::string text(bytes.size(), '\0');
    std::ranges::transform(
        bytes,
        text.begin(),
        [](std::byte byte) noexcept
        {
            return static_cast<char>(byte);
        }
    );
    return text;
}

/** @brief Decodes a request body into `T`, mapping empty/invalid input to `AppError`. */
template<class T>
[[nodiscard]] std::expected<T, error::AppError>
decode_model(std::string_view content_type, std::string_view data)
{
    if (data.empty()) {
        return std::unexpected{empty_request_error()};
    }
    auto parsed = serde::Ser::deserialize<T>(content_type, data);
    if (!parsed) {
        return std::unexpected{invalid_json_error(parsed.error())};
    }
    return std::move(*parsed);
}

} // namespace serde::support
