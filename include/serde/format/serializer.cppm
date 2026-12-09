module;
#include <regex>
#include <rfl.hpp>
#include <rfl/to_generic.hpp>

export module serde:serializer;

import std;
import interfaces;
import serde_core;
import serde_model;
import :serde_facade;
import :error;

namespace serializer_detail {

template<class V>
class field_value
{
public:
    using type = V;
};

template<class V>
    requires requires { typename V::value_type; }
class field_value<V>
{
public:
    using type = typename field_value<typename V::value_type>::type;
};

template<class V>
    requires requires { typename V::element_type; }
class field_value<V>
{
public:
    using type = typename field_value<typename V::element_type>::type;
};

template<class Field, class Other, bool WantMany>
[[nodiscard]] consteval bool field_matches()
{
    using value_type = typename Field::ValueType;
    using inner_type = typename field_value<value_type>::type;
    constexpr bool is_other = std::same_as<std::remove_cvref_t<inner_type>, Other>;
    constexpr bool is_many = std::ranges::range<value_type> &&
                             !std::same_as<std::remove_cvref_t<value_type>, std::string>;
    return is_other && (is_many == WantMany);
}

template<class Side, class Other, bool WantMany>
[[nodiscard]] consteval std::size_t count_fields()
{
    using fields_type = decltype(serde::Serializable<Side>::fields());
    return []<std::size_t... I>(std::index_sequence<I...>)
    {
        return (
            std::size_t{0} + ... +
            (field_matches<std::tuple_element_t<I, fields_type>, Other, WantMany>() ? 1u : 0u)
        );
    }(std::make_index_sequence<std::tuple_size_v<fields_type>>{});
}

template<class Fields, std::size_t... I>
auto field_types_of(std::index_sequence<I...>)
    -> std::tuple<typename std::tuple_element_t<I, Fields>::ValueType...>;

/**
 * @brief Detects a model-owned `validate()` returning something bool-testable.
 * @note `Serializer<T>::validate()` yields explicit-bool `std::expected`, so it cannot recurse.
 */
template<class T>
concept IHasValidate = requires(const T& value) {
    { value.validate() } -> std::convertible_to<bool>;
};

/** @brief `required` rule: optionals must be engaged, pointers non-null, others are present. */
template<class V>
[[nodiscard]] constexpr bool present(const V& value)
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
[[nodiscard]] constexpr bool empty(const V& value)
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

/** @brief Effective wire key for a field — the override when set, else the declared name. */
template<class Fd>
[[nodiscard]] std::string_view wire_key()
{
    const std::string_view override_name = Fd::options.m_wire_name;
    return override_name.empty() ? Fd::name.string_view() : override_name;
}

} // namespace serializer_detail

export namespace serde {

enum class Relation
{
    none,
    one_to_one,
    one_to_many,
    many_to_one,
    many_to_many,
};

template<class T>
class Serializer
{
public:
    static constexpr std::string_view content_type = json_content_type;

    class metadata
    {
    public:
        using fields_type = decltype(serde::Serializable<T>::fields());

        static constexpr std::size_t field_count()
        {
            return std::tuple_size_v<fields_type>;
        }

        static constexpr auto field_names()
        {
            return []<std::size_t... I>(std::index_sequence<I...>)
            {
                return std::array<std::string_view, sizeof...(I)>{
                    std::tuple_element_t<I, fields_type>::name...
                };
            }(std::make_index_sequence<std::tuple_size_v<fields_type>>{});
        }

        using field_types = decltype(serializer_detail::field_types_of<fields_type>(
            std::make_index_sequence<std::tuple_size_v<fields_type>>{}
        ));
    };

    template<class Other>
    [[nodiscard]] static consteval Relation relationship()
    {
        constexpr auto left_single = serializer_detail::count_fields<T, Other, false>();
        constexpr auto left_many = serializer_detail::count_fields<T, Other, true>();
        constexpr auto right_single = serializer_detail::count_fields<Other, T, false>();
        constexpr auto right_many = serializer_detail::count_fields<Other, T, true>();

        if constexpr (left_many > 0 && right_many > 0) {
            return Relation::many_to_many;
        } else if constexpr (left_many > 0) {
            return Relation::one_to_many;
        } else if constexpr (right_many > 0) {
            return Relation::many_to_one;
        } else if constexpr (left_single > 0 && right_single > 0) {
            return Relation::one_to_one;
        } else {
            return Relation::none;
        }
    }

    /**
     * @brief Builds the field-filtered wire document for `object`.
     * @note Matching uses `FieldDesc::name`; emitted keys honour `FieldOptions::wire_name`.
     * @param object the model instance to read fields from.
     * @param fields declared names to include; empty means all, in declaration order.
     * @param op optional wire op that masks fields disabled for it.
     * @return a `serde::Value::Object`, ready for `Ser::serialize`.
     */
    [[nodiscard]] static serde::Value build_value(
        const T& object,
        std::span<const std::string_view> fields = {},
        std::optional<WireOp> op = std::nullopt
    )
    {
        serde::Value::Object document{};
        const auto wanted = [fields](std::string_view name)
        {
            if (fields.empty()) {
                return true;
            }
            return std::ranges::find(fields, name) != fields.end();
        };

        std::apply(
            [&](auto... field)
            {
                (
                    [&]
                    {
                        using Fd = decltype(field);
                        if (!wanted(Fd::name.string_view())) {
                            return;
                        }
                        if (op.has_value() && !serde::WireOps::enabled<Fd>(*op)) {
                            return;
                        }
                        // Keep the whole normalize -> FieldConverter -> rfl::to_generic chain in
                        // one full-expression: getters may return temporaries.
                        auto converted = FieldConverter<
                            std::remove_cvref_t<decltype(serde::FieldAccess::value<Fd>(object))>>::
                            to_rfl(serde::FieldAccess::value<Fd>(object));
                        document.insert(
                            std::string{serializer_detail::wire_key<Fd>()},
                            serde::Value{rfl::to_generic(converted)}
                        );
                    }(),
                    ...);
            },
            serde::Serializable<T>::fields()
        );
        return serde::Value{std::move(document)};
    }

    /**
     * @brief Serializes only the requested declared fields, in declaration order.
     * @note Infallible today; the error channel keeps the signature symmetric.
     * @param fields field names to include; empty means all fields.
     * @return the encoded document.
     */
    [[nodiscard]] std::expected<std::string, error::AppError>
    serialize(std::span<const std::string_view> fields = {}) const
    {
        const auto bytes =
            Ser::serialize(content_type, build_value(static_cast<const T&>(*this), fields));
        return std::string{reinterpret_cast<const char*>(bytes.data()), bytes.size()};
    }

    /**
     * @brief Serializes only fields enabled for `op` by their FieldOptions wire mask.
     * @param op the wire operation being served.
     * @param fields additional name filter; empty means every eligible field.
     * @return the encoded document.
     */
    [[nodiscard]] std::expected<std::string, error::AppError>
    serialize_for(WireOp op, std::span<const std::string_view> fields = {}) const
    {
        const auto bytes =
            Ser::serialize(content_type, build_value(static_cast<const T&>(*this), fields, op));
        return std::string{reinterpret_cast<const char*>(bytes.data()), bytes.size()};
    }

    /**
     * @brief Runs the model's `validate()`, then every `FieldOptions` rule in order.
     * @return void on success, or the first failure as an `AppError`.
     */
    [[nodiscard]] std::expected<void, error::AppError> validate() const
    {
        return validate_value(static_cast<const T&>(*this));
    }

    /**
     * @brief Static counterpart of `validate()`, usable without a CRTP instance.
     * @param object the model instance to validate.
     * @return void on success, or the first failure as an `AppError`.
     */
    [[nodiscard]] static std::expected<void, error::AppError> validate_value(const T& object)
    {
        std::expected<void, error::AppError> outcome{};

        if constexpr (serializer_detail::IHasValidate<T>) {
            if (!object.validate()) {
                return std::unexpected{error::AppErrorBuilder{}(
                    error::AppErrorKind::VALIDATION_FAILED,
                    "validation failed"
                )};
            }
        }

        std::apply(
            [&](auto... field)
            {
                (
                    [&]
                    {
                        if (!outcome) {
                            return;
                        }
                        using Fd = decltype(field);
                        const std::string name{serializer_detail::wire_key<Fd>()};
                        const auto check = [&](const auto& value)
                        {
                            if (Fd::options.m_required && !serializer_detail::present(value)) {
                                outcome = std::unexpected{error::AppErrorBuilder{}(
                                    error::AppErrorKind::VALIDATION_FAILED,
                                    std::format("required field '{}' is missing", name)
                                )};
                                return;
                            }
                            if (Fd::options.m_non_empty && serializer_detail::empty(value)) {
                                outcome = std::unexpected{error::AppErrorBuilder{}(
                                    error::AppErrorKind::VALIDATION_FAILED,
                                    std::format("field '{}' must not be empty", name)
                                )};
                                return;
                            }
                            if (!Fd::options.m_pattern.empty() &&
                                !serializer_detail::matches_pattern(
                                    Fd::options.m_pattern.view(),
                                    value
                                )) {
                                outcome = std::unexpected{error::AppErrorBuilder{}(
                                    error::AppErrorKind::VALIDATION_FAILED,
                                    std::format("field '{}' failed pattern validation", name)
                                )};
                                return;
                            }
                            if (Fd::options.m_validator != nullptr &&
                                !Fd::options.m_validator(
                                    static_cast<const void*>(std::addressof(value))
                                )) {
                                outcome = std::unexpected{error::AppErrorBuilder{}(
                                    error::AppErrorKind::VALIDATION_FAILED,
                                    std::format("field '{}' failed validation", name)
                                )};
                            }
                        };
                        check(serde::FieldAccess::value<Fd>(object));
                    }(),
                    ...);
            },
            serde::Serializable<T>::fields()
        );
        return outcome;
    }

    /**
     * @brief Parses `data` into `T`, then validates the result.
     * @param type the content-type to decode with; empty means this serializer's own.
     * @param data the raw request text.
     * @return the validated model, or an `AppError` describing the failure.
     */
    [[nodiscard]] static std::expected<T, error::AppError>
    to_model(std::string_view type, std::string_view data)
    {
        if (data.empty()) {
            return std::unexpected{
                error::AppErrorBuilder{}(error::AppErrorKind::EMPTY_REQUEST, "empty request")
            };
        }
        auto parsed = Ser::deserialize<T>(type.empty() ? content_type : type, data);
        if (!parsed) {
            return std::unexpected{
                error::AppErrorBuilder{}(error::AppErrorKind::INVALID_JSON, parsed.error())
            };
        }
        T model = std::move(*parsed);
        auto validated = validate_value(model);
        if (!validated) {
            return std::unexpected{std::move(validated.error())};
        }
        return model;
    }

    /**
     * @brief Encodes the whole model, every field in declaration order.
     * @param type the content-type to encode with; empty means this serializer's own.
     * @return the encoded text.
     */
    [[nodiscard]] std::expected<std::string, error::AppError>
    from_model(std::string_view type) const
    {
        const auto bytes =
            Ser::serialize(type.empty() ? content_type : type, static_cast<const T&>(*this));
        return std::string{reinterpret_cast<const char*>(bytes.data()), bytes.size()};
    }

    /**
     * @brief Encodes the model through its declared wire view, not every field.
     * @param type the content-type to encode with; empty means this serializer's own.
     * @return the encoded text.
     */
    [[nodiscard]] std::expected<std::string, error::AppError>
    from_model_view(std::string_view type) const
    {
        constexpr auto fields = wire_fields<T, T::wire_view>();
        const auto bytes = Ser::serialize(
            type.empty() ? content_type : type,
            build_value(static_cast<const T&>(*this), fields)
        );
        return std::string{reinterpret_cast<const char*>(bytes.data()), bytes.size()};
    }

    /**
     * @brief Parses and validates an inbound request body into `T`.
     * @param req the request whose body and content-type are read.
     * @return the validated model, or an `AppError` describing the failure.
     */
    [[nodiscard]] static std::expected<T, error::AppError>
    from_request(interfaces::io::IRequest& req)
    {
        const auto body = req.body_as_string();
        if (body.empty()) {
            return std::unexpected{
                error::AppErrorBuilder{}(error::AppErrorKind::EMPTY_REQUEST, "empty request")
            };
        }
        const auto ct = req.get_content_type();
        return to_model(ct, body);
    }

    /**
     * @brief Validates and writes `*this` as a 200 response, then calls `send`.
     * @note On validation or encoding failure, the error response is sent instead.
     * @param res the response to populate.
     * @param send the completion callback, invoked exactly once.
     */
    void to_response(interfaces::io::IResponse& res, std::function<void()> send) const
    {
        auto validated = validate_value(static_cast<const T&>(*this));
        if (!validated) {
            validated.error().send(res, send);
            return;
        }
        auto text = [&]
        {
            if constexpr (requires {
                              T::field_metadata();
                              T::wire_view;
                          }) {
                return from_model_view(content_type);
            } else {
                return from_model(content_type);
            }
        }();
        if (!text) {
            text.error().send(res, send);
            return;
        }
        res.set_status(interfaces::io::types::Status::OK);
        std::vector<std::byte> body_bytes{};
        body_bytes.reserve(text->size());
        for (const char ch: *text) {
            body_bytes.push_back(static_cast<std::byte>(ch));
        }
        res.set_body(std::move(body_bytes));
        send();
    }

    /**
     * @brief Validates and writes `*this` as a 200 response through `sink`.
     * @note On validation or encoding failure, the sink receives the error response.
     * @param sink the response sink to populate and flush.
     */
    void to_response(interfaces::io::ResponseSink& sink) const
    {
        auto validated = validate_value(static_cast<const T&>(*this));
        if (!validated) {
            validated.error().send(sink);
            return;
        }
        auto text = [&]
        {
            if constexpr (requires {
                              T::field_metadata();
                              T::wire_view;
                          }) {
                return from_model_view(content_type);
            } else {
                return from_model(content_type);
            }
        }();
        if (!text) {
            text.error().send(sink);
            return;
        }
        sink.set_status(interfaces::io::types::Status::OK);
        std::vector<std::byte> body_bytes{};
        body_bytes.reserve(text->size());
        for (const char ch: *text) {
            body_bytes.push_back(static_cast<std::byte>(ch));
        }
        sink.set_body(std::move(body_bytes));
        sink.send();
    }

    /**
     * @brief Parses and validates a request into `T`, or replies with the error.
     * @note On failure the error response goes through `sink` and `nullopt` comes back.
     * @param req the inbound request.
     * @param sink the sink used to send an error response.
     * @return the model, or `nullopt` when the caller should stop.
     */
    [[nodiscard]] static std::optional<T>
    pass(interfaces::io::IRequest& req, interfaces::io::ResponseSink& sink)
    {
        auto parsed = from_request(req);
        if (!parsed) {
            parsed.error().send(sink);
            return std::nullopt;
        }
        auto validated = validate_value(*parsed);
        if (!validated) {
            validated.error().send(sink);
            return std::nullopt;
        }
        return std::move(*parsed);
    }
};

/**
 * @brief CRTP serializer for vectors of serializable models.
 * @note Each element becomes the same field-filtered object `Serializer<T>` emits.
 */
template<class T>
class Serializer<std::vector<T>> : public std::vector<T>
{
public:
    static constexpr std::string_view content_type = json_content_type;

    /**
     * @brief Serializes every element with the requested fields, as one JSON array.
     * @param fields field names to include per element; empty means all fields.
     * @return the encoded array document.
     */
    [[nodiscard]] std::expected<std::string, error::AppError>
    serialize(std::span<const std::string_view> fields = {}) const
    {
        return serialize_values(static_cast<const std::vector<T>&>(*this), fields);
    }

    /**
     * @brief Serializes every element with only the fields enabled for `op`.
     * @param op the wire operation being served.
     * @param fields additional name filter; empty means every eligible field.
     * @return the encoded array document.
     */
    [[nodiscard]] std::expected<std::string, error::AppError>
    serialize_for(WireOp op, std::span<const std::string_view> fields = {}) const
    {
        return serialize_values(static_cast<const std::vector<T>&>(*this), fields, op);
    }

    /**
     * @brief Parses a request body into a vector of `T`, or replies with the error.
     * @note On failure the error response goes through `sink` and `nullopt` comes back.
     * @param req the inbound request.
     * @param sink the sink used to send an error response.
     * @return the elements, or `nullopt` when the caller should stop.
     */
    [[nodiscard]] static std::optional<std::vector<T>>
    pass(interfaces::io::IRequest& req, interfaces::io::ResponseSink& sink)
    {
        const auto body = req.body_as_string();
        if (body.empty()) {
            error::AppErrorBuilder{}(error::AppErrorKind::EMPTY_REQUEST, "empty request")
                .send(sink);
            return std::nullopt;
        }
        const auto ct = req.get_content_type();
        auto parsed = Ser::deserialize<std::vector<T>>(ct.empty() ? content_type : ct, body);
        if (!parsed) {
            error::AppErrorBuilder{}(error::AppErrorKind::INVALID_JSON, parsed.error()).send(sink);
            return std::nullopt;
        }
        return std::move(*parsed);
    }

    /**
     * @brief Encodes `elements` as one array of field-filtered objects.
     * @param elements the models to encode, in order.
     * @param fields field names to include per element; empty means all fields.
     * @param op optional wire op that masks fields disabled for it.
     * @return the encoded array document.
     */
    [[nodiscard]] static std::expected<std::string, error::AppError> serialize_values(
        const std::vector<T>& elements,
        std::span<const std::string_view> fields = {},
        std::optional<WireOp> op = std::nullopt
    )
    {
        serde::Value::Array array{};
        for (const auto& element: elements) {
            // Per-element field-filtered serialization, kept as a Value so no extra wire
            // round-trip is needed before the whole array is encoded.
            array.emplace_back(Serializer<T>::build_value(element, fields, op));
        }
        const auto bytes = Ser::serialize(content_type, serde::Value{std::move(array)});
        return std::string{reinterpret_cast<const char*>(bytes.data()), bytes.size()};
    }
};

// ─── Ser facade validation ────────────────────────────────────────────────────
// Declared in :serde_facade with a deduced return type (that partition cannot import
// :error without a cycle); defined here where AppError is reachable.

template<typename T>
auto Ser::validate(const T& object)
{
    return Serializer<T>::validate_value(object);
}

} // namespace serde
