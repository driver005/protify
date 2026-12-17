module;

export module serde:model_codec_vector;

import std;
import interfaces;
import serde_core;
import serde_types;
import :facade;
import :error;
import :model_codec;

export namespace serde {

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
