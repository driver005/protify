module;

#include <regex>
#include <rfl/to_generic.hpp>

export module serde:support_definitions;

import std;
import serde_core;
import serde_model;
import :serde_facade;
import :error;
import :support_functions;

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

/** @brief Validation rules for one field value type. */
template<class V>
struct ValueRules
{
    /** @brief `required` rule: optionals must be engaged, pointers non-null, others pass. */
    [[nodiscard]] static constexpr bool present(const V& value)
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
    [[nodiscard]] static constexpr bool empty(const V& value)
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
    [[nodiscard]] static bool matches_pattern(std::string_view pattern, const V& value)
    {
        if constexpr (requires { value.has_value(); }) {
            if (!value.has_value()) {
                return true;
            }
            return ValueRules<std::remove_cvref_t<decltype(*value)>>::matches_pattern(
                pattern,
                *value
            );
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
};

/** @brief Serialization and validation operations for one field descriptor. */
template<class Fd>
struct FieldSupport
{
    /** @brief Effective wire key for a field: the override when set, else its name. */
    [[nodiscard]] static std::string_view wire_key()
    {
        const std::string_view override_name = Fd::options.m_wire_name;
        return override_name.empty() ? Fd::name.string_view() : override_name;
    }

    /** @brief Appends one selected field to the wire object. */
    template<class T>
    static void append(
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
        document.insert(std::string{wire_key()}, serde::Value{rfl::to_generic(converted)});
    }

    /** @brief Runs one field's configured validation rules in declaration order. */
    template<class V>
    [[nodiscard]] static std::optional<error::AppError> validate(const V& value)
    {
        const std::string name{wire_key()};
        if (Fd::options.m_required && !ValueRules<V>::present(value)) {
            return validation_error(std::format("required field '{}' is missing", name));
        }
        if (Fd::options.m_non_empty && ValueRules<V>::empty(value)) {
            return validation_error(std::format("field '{}' must not be empty", name));
        }
        if (!Fd::options.m_pattern.empty() &&
            !ValueRules<V>::matches_pattern(Fd::options.m_pattern.view(), value)) {
            return validation_error(std::format("field '{}' failed pattern validation", name));
        }
        if (Fd::options.m_validator != nullptr &&
            !Fd::options.m_validator(static_cast<const void*>(std::addressof(value)))) {
            return validation_error(std::format("field '{}' failed validation", name));
        }
        return std::nullopt;
    }

    /** @brief Records the first field validation failure, if any. */
    template<class T>
    static void check(std::optional<error::AppError>& failure, const T& object)
    {
        if (!failure) {
            failure = validate(serde::FieldAccess::value<Fd>(object));
        }
    }
};

/** @brief Serialization and validation operations for one model type. */
template<class T>
struct ModelSupport
{
    /** @brief Detects a model-owned `validate()` returning something bool-testable. */
    [[nodiscard]] static consteval bool has_validate()
    {
        return requires(const T& value) {
            { value.validate() } -> std::convertible_to<bool>;
        };
    }

    /** @brief Appends every field selected by `fields` and `op` to the wire object. */
    static void append(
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
                (FieldSupport<std::remove_cvref_t<decltype(field)>>::append(
                     document,
                     object,
                     wanted,
                     op
                 ),
                 ...);
            },
            serde::Serializable<T>::fields()
        );
    }

    /** @brief Validates every field of `object` in declaration order. */
    [[nodiscard]] static std::expected<void, error::AppError> validate_fields(const T& object)
    {
        std::optional<error::AppError> failure{};
        std::apply(
            [&](const auto&... field)
            {
                (FieldSupport<std::remove_cvref_t<decltype(field)>>::check(failure, object), ...);
            },
            serde::Serializable<T>::fields()
        );
        if (failure) {
            return std::unexpected{std::move(*failure)};
        }
        return {};
    }

    /** @brief Runs model-level and field-level validation for `object`. */
    [[nodiscard]] static std::expected<void, error::AppError> validate(const T& object)
    {
        if constexpr (has_validate()) {
            if (!object.validate()) {
                return std::unexpected{validation_error("validation failed")};
            }
        }
        return validate_fields(object);
    }

    /** @brief Decodes a request body into `T`, mapping empty/invalid input to `AppError`. */
    [[nodiscard]] static std::expected<T, error::AppError>
    decode(const Serde& service, std::string_view content_type, std::string_view data)
    {
        if (data.empty()) {
            return std::unexpected{empty_request_error()};
        }
        auto parsed = service.deserialize<T>(content_type, data);
        if (!parsed) {
            return std::unexpected{invalid_json_error(parsed.error())};
        }
        return std::move(*parsed);
    }
};

/** @brief Counts single-valued and multi-valued references from `Side` to `Other`. */
template<class Side, class Other>
struct FieldCounts
{
    /** @brief Tests whether a field references `Other` as single or many-valued. */
    template<class Field, bool WantMany>
    [[nodiscard]] static consteval bool matches()
    {
        using value_type = typename Field::ValueType;
        using inner_type = typename FieldValue<value_type>::type;
        constexpr bool is_other = std::same_as<std::remove_cvref_t<inner_type>, Other>;
        constexpr bool is_many = std::ranges::range<value_type> &&
                                 !std::same_as<std::remove_cvref_t<value_type>, std::string>;
        return is_other && (is_many == WantMany);
    }

    /** @brief Counts matching fields with the requested cardinality. */
    template<bool WantMany>
    [[nodiscard]] static consteval std::size_t count()
    {
        using fields_type = decltype(serde::Serializable<Side>::fields());
        return []<std::size_t... I>(std::index_sequence<I...>)
        {
            return (
                std::size_t{0} + ... +
                (matches<std::tuple_element_t<I, fields_type>, WantMany>() ? std::size_t{1}
                                                                           : std::size_t{0})
            );
        }(std::make_index_sequence<std::tuple_size_v<fields_type>>{});
    }

    static constexpr std::size_t single = count<false>();
    static constexpr std::size_t many = count<true>();
};

/** @brief Builds the tuple of field value types for `Fields`. */
template<class Fields>
struct FieldTypes
{
private:
    template<std::size_t... I>
    static auto build(std::index_sequence<I...>)
        -> std::tuple<typename std::tuple_element_t<I, Fields>::ValueType...>;

public:
    using type = decltype(build(std::make_index_sequence<std::tuple_size_v<Fields>>{}));
};

} // namespace serde::support
