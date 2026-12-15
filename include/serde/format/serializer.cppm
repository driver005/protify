module;

export module serde:serializer;

import std;
import interfaces;
import serde_core;
import serde_types;
import :serde_facade;
import :error;
import :support;

export namespace serde {

template<class T>
class Serializer
{
public:
    static constexpr std::string_view content_type = json_content_type;

    class Metadata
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

        using field_types = typename support::FieldTypes<fields_type>::type;
    };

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

    /**
     * @brief Builds the field-filtered wire document for `object`.
     * @note Matching uses `FieldDesc::name`; emitted keys honour `FieldOptions::wire_name`.
     * @param object the model instance to read fields from.
     * @param fields declared names to include; empty means all, in declaration order.
     * @param op optional wire op that masks fields disabled for it.
     * @return a `serde::Value::Object`, ready for `Serde::serialize`.
     */
    [[nodiscard]] static serde::Value build_value(
        const T& object,
        std::span<const std::string_view> fields = {},
        std::optional<WireOp> op = std::nullopt
    )
    {
        serde::Value::Object document{};
        support::ModelSupport<T>::append(document, object, fields, op);
        return serde::Value{std::move(document)};
    }

    /**
     * @brief Serializes only the requested declared fields, in declaration order.
     * @note Infallible today; the error channel keeps the signature symmetric.
     * @param fields field names to include; empty means all fields.
     * @return the encoded document.
     */
    [[nodiscard]] std::expected<std::string, error::AppError>
    serialize(const Serde& service, std::span<const std::string_view> fields = {}) const
    {
        return support::as_text(service.serialize(content_type, build_value(model(), fields)));
    }

    /**
     * @brief Serializes only fields enabled for `op` by their FieldOptions wire mask.
     * @param op the wire operation being served.
     * @param fields additional name filter; empty means every eligible field.
     * @return the encoded document.
     */
    [[nodiscard]] std::expected<std::string, error::AppError> serialize_for(
        const Serde& service,
        WireOp op,
        std::span<const std::string_view> fields = {}
    ) const
    {
        return support::as_text(service.serialize(content_type, build_value(model(), fields, op)));
    }

    /**
     * @brief Runs the model's `validate()`, then every `FieldOptions` rule in order.
     * @return void on success, or the first failure as an `AppError`.
     */
    [[nodiscard]] std::expected<void, error::AppError> validate() const
    {
        return validate_value(model());
    }

    /**
     * @brief Static counterpart of `validate()`, usable without a CRTP instance.
     * @param object the model instance to validate.
     * @return void on success, or the first failure as an `AppError`.
     */
    [[nodiscard]] static std::expected<void, error::AppError> validate_value(const T& object)
    {
        return support::ModelSupport<T>::validate(object);
    }

    /**
     * @brief Parses `data` into `T`, then validates the result.
     * @param type the content-type to decode with; empty means this serializer's own.
     * @param data the raw request text.
     * @return the validated model, or an `AppError` describing the failure.
     */
    [[nodiscard]] static std::expected<T, error::AppError>
    to_model(const Serde& service, std::string_view type, std::string_view data)
    {
        auto parsed = support::ModelSupport<T>::decode(
            service,
            support::content_type_or_default(type, content_type),
            data
        );
        if (!parsed) {
            return std::unexpected{std::move(parsed.error())};
        }
        auto validated = validate_value(*parsed);
        if (!validated) {
            return std::unexpected{std::move(validated.error())};
        }
        return std::move(*parsed);
    }

    /**
     * @brief Encodes the whole model, every field in declaration order.
     * @param type the content-type to encode with; empty means this serializer's own.
     * @return the encoded text.
     */
    [[nodiscard]] std::expected<std::string, error::AppError>
    from_model(const Serde& service, std::string_view type) const
    {
        return support::as_text(
            service.serialize(support::content_type_or_default(type, content_type), model())
        );
    }

    /**
     * @brief Encodes the model through its declared wire view, not every field.
     * @param type the content-type to encode with; empty means this serializer's own.
     * @return the encoded text.
     */
    [[nodiscard]] std::expected<std::string, error::AppError>
    from_model_view(const Serde& service, std::string_view type) const
    {
        constexpr auto fields = wire_fields<T, T::wire_view>();
        return support::as_text(service.serialize(
            support::content_type_or_default(type, content_type),
            build_value(model(), fields)
        ));
    }

    /**
     * @brief Parses and validates an inbound request body into `T`.
     * @param req the request whose body and content-type are read.
     * @return the validated model, or an `AppError` describing the failure.
     */
    [[nodiscard]] static std::expected<T, error::AppError>
    from_request(const Serde& service, interfaces::io::IRequest& req)
    {
        return to_model(service, req.get_content_type(), req.body_as_string());
    }

    /**
     * @brief Validates and writes `*this` as a 200 response, then calls `send`.
     * @note On validation or encoding failure, the error response is sent instead.
     * @param res the response to populate.
     * @param send the completion callback, invoked exactly once.
     */
    void to_response(
        const Serde& service,
        interfaces::io::IResponse& res,
        std::function<void()> send
    ) const
    {
        auto ready = prepare_ok_response(service, res);
        if (!ready) {
            ready.error().send(service, res, std::move(send));
            return;
        }
        send();
    }

    /**
     * @brief Validates and writes `*this` as a 200 response through `sink`.
     * @note On validation or encoding failure, the sink receives the error response.
     * @param sink the response sink to populate and flush.
     */
    void to_response(const Serde& service, interfaces::io::ResponseSink& sink) const
    {
        auto ready = prepare_ok_response(service, sink);
        if (!ready) {
            ready.error().send(service, sink);
            return;
        }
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
    pass(const Serde& service, interfaces::io::IRequest& req, interfaces::io::ResponseSink& sink)
    {
        auto parsed = from_request(service, req);
        if (!parsed) {
            parsed.error().send(service, sink);
            return std::nullopt;
        }
        return std::move(*parsed);
    }

private:
    /** @brief Returns the concrete model behind the CRTP base. */
    [[nodiscard]] const T& model() const noexcept
    {
        return static_cast<const T&>(*this);
    }

    /** @brief Encodes the model using its wire view when one is declared. */
    [[nodiscard]] std::expected<std::string, error::AppError>
    encode_for_response(const Serde& service) const
    {
        if constexpr (requires {
                          T::field_metadata();
                          T::wire_view;
                      }) {
            return from_model_view(service, content_type);
        } else {
            return from_model(service, content_type);
        }
    }

    /** @brief Validates and fills `response` with a 200 body on success. */
    template<class Response>
    [[nodiscard]] std::expected<void, error::AppError>
    prepare_ok_response(const Serde& service, Response& response) const
    {
        auto validated = validate_value(model());
        if (!validated) {
            return std::unexpected{std::move(validated.error())};
        }
        auto text = encode_for_response(service);
        if (!text) {
            return std::unexpected{std::move(text.error())};
        }
        response.set_status(interfaces::io::types::Status::OK);
        response.set_body(support::as_bytes(*text));
        return {};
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
    serialize(const Serde& service, std::span<const std::string_view> fields = {}) const
    {
        return serialize_values(service, static_cast<const std::vector<T>&>(*this), fields);
    }

    /**
     * @brief Serializes every element with only the fields enabled for `op`.
     * @param op the wire operation being served.
     * @param fields additional name filter; empty means every eligible field.
     * @return the encoded array document.
     */
    [[nodiscard]] std::expected<std::string, error::AppError> serialize_for(
        const Serde& service,
        WireOp op,
        std::span<const std::string_view> fields = {}
    ) const
    {
        return serialize_values(service, static_cast<const std::vector<T>&>(*this), fields, op);
    }

    /**
     * @brief Parses a request body into a vector of `T`, or replies with the error.
     * @note On failure the error response goes through `sink` and `nullopt` comes back.
     * @param req the inbound request.
     * @param sink the sink used to send an error response.
     * @return the elements, or `nullopt` when the caller should stop.
     */
    [[nodiscard]] static std::optional<std::vector<T>>
    pass(const Serde& service, interfaces::io::IRequest& req, interfaces::io::ResponseSink& sink)
    {
        auto parsed = support::ModelSupport<std::vector<T>>::decode(
            service,
            support::content_type_or_default(req.get_content_type(), content_type),
            req.body_as_string()
        );
        if (!parsed) {
            parsed.error().send(service, sink);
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
        const Serde& service,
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
        return support::as_text(service.serialize(content_type, serde::Value{std::move(array)}));
    }
};

// ─── Ser facade validation ────────────────────────────────────────────────────
// Declared in :serde_facade with a deduced return type (that partition cannot import
// :error without a cycle); defined here where AppError is reachable.

template<typename T>
auto Serde::validate(const T& object) const
{
    return Serializer<T>::validate_value(object);
}

} // namespace serde
