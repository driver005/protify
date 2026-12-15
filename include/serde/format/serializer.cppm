module;

#include <regex>
#include <rfl/to_generic.hpp>

export module serde:serializer;

import std;
import interfaces;
import serde_core;
import serde_model;
import serde_types;
import :facade;
import :error;
import :support;

export namespace serde {

/** @brief Compile-time schema for one serializable model type. */
template<class T>
class ModelSchema
{
public:
    static constexpr std::string_view content_type = json_content_type;
    using fields_type = decltype(serde::Serializable<T>::fields());
    using field_types = typename support::FieldTypes<fields_type>::type;

    /** @brief Number of declared fields on the model. */
    [[nodiscard]] static constexpr std::size_t field_count()
    {
        return std::tuple_size_v<fields_type>;
    }

    /** @brief Declared field names in declaration order. */
    [[nodiscard]] static constexpr auto field_names()
    {
        return []<std::size_t... I>(std::index_sequence<I...>)
        {
            return std::array<std::string_view, sizeof...(I)>{
                std::tuple_element_t<I, fields_type>::name...
            };
        }(std::make_index_sequence<std::tuple_size_v<fields_type>>{});
    }

    /** @brief Cardinality relation between `T` and `Other`. */
    template<class Other>
    [[nodiscard]] static consteval Relation relationship()
    {
        constexpr auto left = support::FieldCounts<T, Other>{};
        constexpr auto right = support::FieldCounts<Other, T>{};

        if constexpr (left.many > 0 && right.many > 0) {
            return Relation::many_to_many;
        } else if constexpr (left.many > 0) {
            return Relation::one_to_many;
        } else if constexpr (right.many > 0) {
            return Relation::many_to_one;
        } else if constexpr (left.single > 0 && right.single > 0) {
            return Relation::one_to_one;
        } else {
            return Relation::none;
        }
    }

    /** @brief Name of the field flagged as the primary key. */
    [[nodiscard]] static constexpr std::string_view pk_column_name()
    {
        std::string_view result;
        std::apply(
            [&](const auto&... field)
            {
                ((field.options.m_db.m_primary_key ? (result = field.name.string_view())
                                                   : std::string_view{}),
                 ...);
            },
            serde::Serializable<T>::fields()
        );
        return result;
    }
};

/** @brief Runtime encode/decode/validation codec for one serializable model type. */
template<class T>
class ModelCodec
{
private:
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

    const Serde& m_serde;

public:
    static constexpr std::string_view content_type = ModelSchema<T>::content_type;

    /** @brief Binds the codec to the serde service it encodes through. */
    explicit ModelCodec(const Serde& service) noexcept :
        m_serde(service)
    {
    }

    /** @brief Builds the field-filtered wire document for `object`. */
    [[nodiscard]] serde::Value build_value(
        const T& object,
        std::span<const std::string_view> fields = {},
        std::optional<WireOp> op = std::nullopt
    ) const
    {
        serde::Value::Object document{};
        const FieldFilter wanted{fields};
        std::apply(
            [&](const auto&... field)
            {
                (append_field<std::remove_cvref_t<decltype(field)>>(document, object, wanted, op),
                 ...);
            },
            serde::Serializable<T>::fields()
        );
        return serde::Value{std::move(document)};
    }

    /** @brief Serializes `value` with the requested fields, in declaration order. */
    [[nodiscard]] std::expected<std::string, error::AppError>
    serialize(const T& value, std::span<const std::string_view> fields = {}) const
    {
        return m_serde.to_text(m_serde.serialize(content_type, build_value(value, fields)));
    }

    /** @brief Serializes fields enabled for `op` by their FieldOptions wire mask. */
    [[nodiscard]] std::expected<std::string, error::AppError>
    serialize_for(const T& value, WireOp op, std::span<const std::string_view> fields = {}) const
    {
        return m_serde.to_text(m_serde.serialize(content_type, build_value(value, fields, op)));
    }

    /** @brief Runs the model's `validate()`, then every `FieldOptions` rule in order. */
    [[nodiscard]] std::expected<void, error::AppError> validate(const T& object) const
    {
        if constexpr (has_validate()) {
            if (!object.validate()) {
                return std::unexpected{validation_error("validation failed")};
            }
        }
        return validate_fields(object);
    }

    /** @brief Parses `data` into `T`, then validates the result. */
    [[nodiscard]] std::expected<T, error::AppError>
    to_model(std::string_view type, std::string_view data) const
    {
        if (data.empty()) {
            return std::unexpected{empty_request_error()};
        }
        auto parsed = m_serde.deserialize<T>(resolve_content_type(type), data);
        if (!parsed) {
            return std::unexpected{invalid_json_error(parsed.error())};
        }
        auto validated = validate(*parsed);
        if (!validated) {
            return std::unexpected{std::move(validated.error())};
        }
        return std::move(*parsed);
    }

    /** @brief Encodes the whole model, every field in declaration order. */
    [[nodiscard]] std::expected<std::string, error::AppError>
    from_model(const T& value, std::string_view type) const
    {
        return m_serde.to_text(m_serde.serialize(resolve_content_type(type), value));
    }

    /** @brief Encodes the model through its declared wire view, not every field. */
    [[nodiscard]] std::expected<std::string, error::AppError>
    from_model_view(const T& value, std::string_view type) const
    {
        constexpr auto fields = wire_fields<T, T::wire_view>();
        return m_serde.to_text(
            m_serde.serialize(resolve_content_type(type), build_value(value, fields))
        );
    }

    /** @brief Parses and validates an inbound request body into `T`. */
    [[nodiscard]] std::expected<T, error::AppError>
    from_request(interfaces::io::IRequest& req) const
    {
        return to_model(req.get_content_type(), req.body_as_string());
    }

    /** @brief Validates and writes `value` as a 200 response, then calls `send`. */
    void to_response(
        const T& value,
        interfaces::io::IResponse& res,
        std::function<void()> send
    ) const
    {
        auto ready = prepare_ok_response(value, res);
        if (!ready) {
            error::ErrorResponder{m_serde}.send(ready.error(), res, std::move(send));
            return;
        }
        send();
    }

    /** @brief Validates and writes `value` as a 200 response through `sink`. */
    void to_response(const T& value, interfaces::io::ResponseSink& sink) const
    {
        auto ready = prepare_ok_response(value, sink);
        if (!ready) {
            error::ErrorResponder{m_serde}.send(ready.error(), sink);
            return;
        }
        sink.send();
    }

    /** @brief Parses and validates a request into `T`, or replies with the error. */
    [[nodiscard]] std::optional<T>
    pass(interfaces::io::IRequest& req, interfaces::io::ResponseSink& sink) const
    {
        auto parsed = from_request(req);
        if (!parsed) {
            error::ErrorResponder{m_serde}.send(parsed.error(), sink);
            return std::nullopt;
        }
        return std::move(*parsed);
    }

private:
    /** @brief Detects a model-owned `validate()` returning something bool-testable. */
    [[nodiscard]] static consteval bool has_validate()
    {
        return requires(const T& value) {
            { value.validate() } -> std::convertible_to<bool>;
        };
    }

    /** @brief Returns `type` when set, otherwise the model's default content type. */
    [[nodiscard]] std::string_view resolve_content_type(std::string_view type) const noexcept
    {
        return type.empty() ? content_type : type;
    }

    /** @brief Effective wire key for a field: the override when set, else its name. */
    template<class Fd>
    [[nodiscard]] std::string_view wire_key() const noexcept
    {
        const std::string_view override_name = Fd::options.m_wire_name;
        return override_name.empty() ? Fd::name.string_view() : override_name;
    }

    /** @brief Appends one selected field to the wire object. */
    template<class Fd, class U>
    void append_field(
        serde::Value::Object& document,
        const U& object,
        const FieldFilter& wanted,
        std::optional<WireOp> op
    ) const
    {
        if (!wanted(Fd::name.string_view())) {
            return;
        }
        if (op.has_value() && !Fd::options.enabled(*op)) {
            return;
        }
        // Keep normalize -> FieldConverter -> rfl::to_generic in one full-expression:
        // getters may return temporaries.
        auto converted =
            FieldConverter<std::remove_cvref_t<decltype(serde::FieldAccess<Fd>{}.value(object))>>::
                to_rfl(serde::FieldAccess<Fd>{}.value(object));
        document.insert(std::string{wire_key<Fd>()}, serde::Value{rfl::to_generic(converted)});
    }

    /** @brief Builds a validation error with the stable wire kind. */
    [[nodiscard]] error::AppError validation_error(std::string message) const
    {
        return error::AppErrorBuilder{}(serde::AppErrorKind::VALIDATION_FAILED, std::move(message));
    }

    /** @brief Builds the empty-request error. */
    [[nodiscard]] error::AppError empty_request_error() const
    {
        return error::AppErrorBuilder{}(serde::AppErrorKind::EMPTY_REQUEST, "empty request");
    }

    /** @brief Builds an invalid-body error from a decode failure. */
    [[nodiscard]] error::AppError invalid_json_error(std::string message) const
    {
        return error::AppErrorBuilder{}(serde::AppErrorKind::INVALID_JSON, std::move(message));
    }

    /** @brief `pattern` rule: string-like values must fully match the configured regex. */
    template<class V>
    [[nodiscard]] bool matches_pattern(std::string_view pattern, const V& value) const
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

    /** @brief Runs one field's configured validation rules in declaration order. */
    template<class Fd, class V>
    [[nodiscard]] std::optional<error::AppError> validate_field(const V& value) const
    {
        const std::string name{wire_key<Fd>()};
        if (Fd::options.m_required && !support::ValueRules<V>::present(value)) {
            return validation_error(std::format("required field '{}' is missing", name));
        }
        if (Fd::options.m_non_empty && support::ValueRules<V>::empty(value)) {
            return validation_error(std::format("field '{}' must not be empty", name));
        }
        if (!Fd::options.m_pattern.empty() &&
            !matches_pattern(Fd::options.m_pattern.view(), value)) {
            return validation_error(std::format("field '{}' failed pattern validation", name));
        }
        if (Fd::options.m_validator != nullptr &&
            !Fd::options.m_validator(static_cast<const void*>(std::addressof(value)))) {
            return validation_error(std::format("field '{}' failed validation", name));
        }
        return std::nullopt;
    }

    /** @brief Records the first field validation failure, if any. */
    template<class Fd, class U>
    void check_field(std::optional<error::AppError>& failure, const U& object) const
    {
        if (!failure) {
            failure = validate_field<Fd>(serde::FieldAccess<Fd>{}.value(object));
        }
    }

    /** @brief Validates every field of `object` in declaration order. */
    [[nodiscard]] std::expected<void, error::AppError> validate_fields(const T& object) const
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

    /** @brief Encodes the model using its wire view when one is declared. */
    [[nodiscard]] std::expected<std::string, error::AppError>
    encode_for_response(const T& value) const
    {
        if constexpr (requires {
                          T::field_metadata();
                          T::wire_view;
                      }) {
            return from_model_view(value, content_type);
        } else {
            return from_model(value, content_type);
        }
    }

    /** @brief Validates and fills `response` with a 200 body on success. */
    template<class Response>
    [[nodiscard]] std::expected<void, error::AppError>
    prepare_ok_response(const T& value, Response& response) const
    {
        auto validated = validate(value);
        if (!validated) {
            return std::unexpected{std::move(validated.error())};
        }
        auto text = encode_for_response(value);
        if (!text) {
            return std::unexpected{std::move(text.error())};
        }
        response.set_status(interfaces::io::types::Status::OK);
        response.set_body(m_serde.to_bytes(*text));
        return {};
    }
};

/** @brief Runtime codec for vectors of serializable models. */
template<class T>
class ModelCodec<std::vector<T>>
{
private:
    const Serde& m_serde;

public:
    static constexpr std::string_view content_type = json_content_type;

    /** @brief Binds the codec to the serde service it encodes through. */
    explicit ModelCodec(const Serde& service) noexcept :
        m_serde(service)
    {
    }

    /** @brief Serializes every element with the requested fields as one array. */
    [[nodiscard]] std::expected<std::string, error::AppError>
    serialize(const std::vector<T>& elements, std::span<const std::string_view> fields = {}) const
    {
        return serialize_values(elements, fields);
    }

    /** @brief Serializes every element with only fields enabled for `op`. */
    [[nodiscard]] std::expected<std::string, error::AppError> serialize_for(
        const std::vector<T>& elements,
        WireOp op,
        std::span<const std::string_view> fields = {}
    ) const
    {
        return serialize_values(elements, fields, op);
    }

    /** @brief Parses a request body into a vector of `T`, or replies with the error. */
    [[nodiscard]] std::optional<std::vector<T>>
    pass(interfaces::io::IRequest& req, interfaces::io::ResponseSink& sink) const
    {
        auto parsed = decode(req.get_content_type(), req.body_as_string());
        if (!parsed) {
            error::ErrorResponder{m_serde}.send(parsed.error(), sink);
            return std::nullopt;
        }
        return std::move(*parsed);
    }

    /** @brief Encodes `elements` as one array of field-filtered objects. */
    [[nodiscard]] std::expected<std::string, error::AppError> serialize_values(
        const std::vector<T>& elements,
        std::span<const std::string_view> fields = {},
        std::optional<WireOp> op = std::nullopt
    ) const
    {
        serde::Value::Array array{};
        const ModelCodec<T> element_codec{m_serde};
        for (const auto& element: elements) {
            array.emplace_back(element_codec.build_value(element, fields, op));
        }
        return m_serde.to_text(m_serde.serialize(content_type, serde::Value{std::move(array)}));
    }

private:
    /** @brief Returns `type` when set, otherwise the vector codec default. */
    [[nodiscard]] std::string_view resolve_content_type(std::string_view type) const noexcept
    {
        return type.empty() ? content_type : type;
    }

    /** @brief Builds the empty-request error. */
    [[nodiscard]] error::AppError empty_request_error() const
    {
        return error::AppErrorBuilder{}(serde::AppErrorKind::EMPTY_REQUEST, "empty request");
    }

    /** @brief Builds an invalid-body error from a decode failure. */
    [[nodiscard]] error::AppError invalid_json_error(std::string message) const
    {
        return error::AppErrorBuilder{}(serde::AppErrorKind::INVALID_JSON, std::move(message));
    }

    /** @brief Decodes a request body into a vector of `T`. */
    [[nodiscard]] std::expected<std::vector<T>, error::AppError>
    decode(std::string_view type, std::string_view data) const
    {
        if (data.empty()) {
            return std::unexpected{empty_request_error()};
        }
        auto parsed = m_serde.deserialize<std::vector<T>>(resolve_content_type(type), data);
        if (!parsed) {
            return std::unexpected{invalid_json_error(parsed.error())};
        }
        return std::move(*parsed);
    }
};

} // namespace serde
