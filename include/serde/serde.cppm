module;

#include <glaze/beve.hpp>
#include <glaze/bson.hpp>
#include <glaze/cbor.hpp>
#include <glaze/csv.hpp>
#include <glaze/json.hpp>
#include <glaze/jsonb.hpp>
#include <glaze/msgpack.hpp>
#include <glaze/toml.hpp>
#include <glaze/yaml.hpp>

export module serde;

import std;

export namespace serde {

/** @brief Typed Glaze codec selected by an HTTP content type. */
class Serde
{
public:
    explicit Serde(std::string_view content_type) :
        m_content_type{content_type}
    {
    }

    /** @brief Returns true when this build can dispatch `content_type` to Glaze. */
    [[nodiscard]] static bool supports(std::string_view content_type) noexcept
    {
        const auto media_type = normalize(content_type);
        return is_json(media_type) || is_beve(media_type) || is_cbor(media_type) ||
               is_jsonb(media_type) || is_bson(media_type) || is_csv(media_type) ||
               is_msgpack(media_type) || is_toml(media_type) || is_yaml(media_type);
    }

    /** @brief Returns the configured content type. */
    [[nodiscard]] const std::string& content_type() const noexcept
    {
        return m_content_type;
    }

    /** @brief Encodes `value` with the Glaze function for the configured content type. */
    template<typename T>
    [[nodiscard]] std::expected<std::string, std::string> encode(const T& value) const
    {
        if (!supports(m_content_type)) {
            return unsupported_content_type();
        }

        const auto media_type = normalize(m_content_type);
        if (is_json(media_type)) {
            if constexpr (requires { glz::write_json(value); }) {
                return encode_json(value);
            } else {
                return unsupported_encode_value(media_type);
            }
        }
        if (is_beve(media_type)) {
            if constexpr (requires { glz::write_beve(value); }) {
                return encode_beve(value);
            } else {
                return unsupported_encode_value(media_type);
            }
        }
        if (is_cbor(media_type)) {
            if constexpr (requires { glz::write_cbor(value); }) {
                return encode_cbor(value);
            } else {
                return unsupported_encode_value(media_type);
            }
        }
        if (is_jsonb(media_type)) {
            if constexpr (requires { glz::write_jsonb(value); }) {
                return encode_jsonb(value);
            } else {
                return unsupported_encode_value(media_type);
            }
        }
        if (is_bson(media_type)) {
            if constexpr (requires { glz::write_bson(value); }) {
                return encode_bson(value);
            } else {
                return unsupported_encode_value(media_type);
            }
        }
        if (is_csv(media_type)) {
            if constexpr (is_csv_supported<T>() && requires { glz::write_csv(value); }) {
                return encode_csv(value);
            } else {
                return unsupported_encode_value(media_type);
            }
        }
        if (is_msgpack(media_type)) {
            if constexpr (requires { glz::write_msgpack(value); }) {
                return encode_msgpack(value);
            } else {
                return unsupported_encode_value(media_type);
            }
        }
        if (is_toml(media_type)) {
            if constexpr (requires { glz::write_toml(value); }) {
                return encode_toml(value);
            } else {
                return unsupported_encode_value(media_type);
            }
        }
        if (is_yaml(media_type)) {
            if constexpr (requires { glz::write_yaml(value); }) {
                return encode_yaml(value);
            } else {
                return unsupported_encode_value(media_type);
            }
        }
        return unsupported_content_type();
    }

    /** @brief Decodes `input` with the Glaze function for the configured content type. */
    template<typename T>
    [[nodiscard]] std::expected<T, std::string> decode(std::string_view input) const
    {
        if (!supports(m_content_type)) {
            return unsupported_content_type();
        }

        const auto media_type = normalize(m_content_type);
        if (is_json(media_type)) {
            if constexpr (requires(T& value, std::string_view data) { glz::read_json(value, data); }) {
                return decode_json<T>(input);
            } else {
                return unsupported_decode_value(media_type);
            }
        }
        if (is_beve(media_type)) {
            if constexpr (requires(T& value, std::string_view data) { glz::read_beve(value, data); }) {
                return decode_beve<T>(input);
            } else {
                return unsupported_decode_value(media_type);
            }
        }
        if (is_cbor(media_type)) {
            if constexpr (requires(T& value, std::string_view data) { glz::read_cbor(value, data); }) {
                return decode_cbor<T>(input);
            } else {
                return unsupported_decode_value(media_type);
            }
        }
        if (is_jsonb(media_type)) {
            if constexpr (requires(T& value, std::string_view data) { glz::read_jsonb(value, data); }) {
                return decode_jsonb<T>(input);
            } else {
                return unsupported_decode_value(media_type);
            }
        }
        if (is_bson(media_type)) {
            if constexpr (requires(T& value, std::string_view data) { glz::read_bson(value, data); }) {
                return decode_bson<T>(input);
            } else {
                return unsupported_decode_value(media_type);
            }
        }
        if (is_csv(media_type)) {
            if constexpr (is_csv_supported<T>() &&
                          requires(T& value, std::string_view data) { glz::read_csv(value, data); }) {
                return decode_csv<T>(input);
            } else {
                return unsupported_decode_value(media_type);
            }
        }
        if (is_msgpack(media_type)) {
            if constexpr (requires(T& value, std::string_view data) { glz::read_msgpack(value, data); }) {
                return decode_msgpack<T>(input);
            } else {
                return unsupported_decode_value(media_type);
            }
        }
        if (is_toml(media_type)) {
            if constexpr (requires(T& value, std::string_view data) { glz::read_toml(value, data); }) {
                return decode_toml<T>(input);
            } else {
                return unsupported_decode_value(media_type);
            }
        }
        if (is_yaml(media_type)) {
            if constexpr (requires(T& value, std::string_view data) { glz::read_yaml(value, data); }) {
                return decode_yaml<T>(input);
            } else {
                return unsupported_decode_value(media_type);
            }
        }
        return unsupported_content_type();
    }

private:
    template<typename T>
    [[nodiscard]] static std::expected<std::string, std::string> encode_json(const T& value)
    {
        auto result = glz::write_json(value);
        if (!result) {
            return std::unexpected{glz::format_error(result.error())};
        }
        return std::move(*result);
    }

    template<typename T>
    [[nodiscard]] static std::expected<std::string, std::string> encode_beve(const T& value)
    {
        auto result = glz::write_beve(value);
        if (!result) {
            return std::unexpected{glz::format_error(result.error())};
        }
        return std::move(*result);
    }

    template<typename T>
    [[nodiscard]] static std::expected<std::string, std::string> encode_cbor(const T& value)
    {
        auto result = glz::write_cbor(value);
        if (!result) {
            return std::unexpected{glz::format_error(result.error())};
        }
        return std::move(*result);
    }

    template<typename T>
    [[nodiscard]] static std::expected<std::string, std::string> encode_jsonb(const T& value)
    {
        auto result = glz::write_jsonb(value);
        if (!result) {
            return std::unexpected{glz::format_error(result.error())};
        }
        return std::move(*result);
    }

    template<typename T>
    [[nodiscard]] static std::expected<std::string, std::string> encode_bson(const T& value)
    {
        auto result = glz::write_bson(value);
        if (!result) {
            return std::unexpected{glz::format_error(result.error())};
        }
        return std::move(*result);
    }

    template<typename T>
    [[nodiscard]] static std::expected<std::string, std::string> encode_csv(const T& value)
    {
        auto result = glz::write_csv(value);
        if (!result) {
            return std::unexpected{glz::format_error(result.error())};
        }
        return std::move(*result);
    }

    template<typename T>
    [[nodiscard]] static std::expected<std::string, std::string> encode_msgpack(const T& value)
    {
        auto result = glz::write_msgpack(value);
        if (!result) {
            return std::unexpected{glz::format_error(result.error())};
        }
        return std::move(*result);
    }

    template<typename T>
    [[nodiscard]] static std::expected<std::string, std::string> encode_toml(const T& value)
    {
        auto result = glz::write_toml(value);
        if (!result) {
            return std::unexpected{glz::format_error(result.error())};
        }
        return std::move(*result);
    }

    template<typename T>
    [[nodiscard]] static std::expected<std::string, std::string> encode_yaml(const T& value)
    {
        auto result = glz::write_yaml(value);
        if (!result) {
            return std::unexpected{glz::format_error(result.error())};
        }
        return std::move(*result);
    }

    template<typename T>
    [[nodiscard]] static std::expected<T, std::string> decode_json(std::string_view input)
    {
        T value{};
        const auto error = glz::read_json(value, input);
        if (error) {
            return std::unexpected{glz::format_error(error, input)};
        }
        return value;
    }

    template<typename T>
    [[nodiscard]] static std::expected<T, std::string> decode_beve(std::string_view input)
    {
        T value{};
        const auto error = glz::read_beve(value, input);
        if (error) {
            return std::unexpected{glz::format_error(error, input)};
        }
        return value;
    }

    template<typename T>
    [[nodiscard]] static std::expected<T, std::string> decode_cbor(std::string_view input)
    {
        T value{};
        const auto error = glz::read_cbor(value, input);
        if (error) {
            return std::unexpected{glz::format_error(error, input)};
        }
        return value;
    }

    template<typename T>
    [[nodiscard]] static std::expected<T, std::string> decode_jsonb(std::string_view input)
    {
        T value{};
        const auto error = glz::read_jsonb(value, input);
        if (error) {
            return std::unexpected{glz::format_error(error, input)};
        }
        return value;
    }

    template<typename T>
    [[nodiscard]] static std::expected<T, std::string> decode_bson(std::string_view input)
    {
        T value{};
        const auto error = glz::read_bson(value, input);
        if (error) {
            return std::unexpected{glz::format_error(error, input)};
        }
        return value;
    }

    template<typename T>
    [[nodiscard]] static std::expected<T, std::string> decode_csv(std::string_view input)
    {
        constexpr glz::opts_csv options{
            .layout = glz::rowwise,
            .use_headers = false,
            .skip_header_row = true,
        };
        T value{};
        const auto error = glz::read<options>(value, input);
        if (error) {
            return std::unexpected{glz::format_error(error, input)};
        }
        return value;
    }

    template<typename T>
    [[nodiscard]] static std::expected<T, std::string> decode_msgpack(std::string_view input)
    {
        T value{};
        const auto error = glz::read_msgpack(value, input);
        if (error) {
            return std::unexpected{glz::format_error(error, input)};
        }
        return value;
    }

    template<typename T>
    [[nodiscard]] static std::expected<T, std::string> decode_toml(std::string_view input)
    {
        T value{};
        const auto error = glz::read_toml(value, input);
        if (error) {
            return std::unexpected{glz::format_error(error, input)};
        }
        return value;
    }

    template<typename T>
    [[nodiscard]] static std::expected<T, std::string> decode_yaml(std::string_view input)
    {
        T value{};
        const auto error = glz::read_yaml(value, input);
        if (error) {
            return std::unexpected{glz::format_error(error, input)};
        }
        return value;
    }

    [[nodiscard]] static constexpr std::string_view normalize(std::string_view content_type) noexcept
    {
        const auto separator = content_type.find(';');
        if (separator != std::string_view::npos) {
            content_type = content_type.substr(0, separator);
        }
        while (!content_type.empty() && is_space(content_type.front())) {
            content_type.remove_prefix(1);
        }
        while (!content_type.empty() && is_space(content_type.back())) {
            content_type.remove_suffix(1);
        }
        return content_type;
    }

    [[nodiscard]] static constexpr bool is_space(char value) noexcept
    {
        return value == ' ' || value == '\t' || value == '\r' || value == '\n';
    }

    [[nodiscard]] static constexpr char lower(char value) noexcept
    {
        return (value >= 'A' && value <= 'Z') ? static_cast<char>(value + ('a' - 'A')) : value;
    }

    [[nodiscard]] static constexpr bool equal(std::string_view left, std::string_view right) noexcept
    {
        if (left.size() != right.size()) {
            return false;
        }
        for (std::size_t index = 0; index < left.size(); ++index) {
            if (lower(left[index]) != lower(right[index])) {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] static constexpr bool is_json(std::string_view media_type) noexcept
    {
        return equal(media_type, "application/json");
    }

    [[nodiscard]] static constexpr bool is_beve(std::string_view media_type) noexcept
    {
        return equal(media_type, "application/beve");
    }

    [[nodiscard]] static constexpr bool is_cbor(std::string_view media_type) noexcept
    {
        return equal(media_type, "application/cbor");
    }

    [[nodiscard]] static constexpr bool is_jsonb(std::string_view media_type) noexcept
    {
        return equal(media_type, "application/jsonb");
    }

    [[nodiscard]] static constexpr bool is_bson(std::string_view media_type) noexcept
    {
        return equal(media_type, "application/bson");
    }

    [[nodiscard]] static constexpr bool is_csv(std::string_view media_type) noexcept
    {
        return equal(media_type, "text/csv");
    }

    [[nodiscard]] static constexpr bool is_msgpack(std::string_view media_type) noexcept
    {
        return equal(media_type, "application/msgpack") ||
               equal(media_type, "application/x-msgpack");
    }

    [[nodiscard]] static constexpr bool is_toml(std::string_view media_type) noexcept
    {
        return equal(media_type, "application/toml");
    }

    [[nodiscard]] static constexpr bool is_yaml(std::string_view media_type) noexcept
    {
        return equal(media_type, "application/yaml") ||
               equal(media_type, "application/x-yaml") ||
               equal(media_type, "text/yaml");
    }

    [[nodiscard]] std::unexpected<std::string> unsupported_content_type() const
    {
        return std::unexpected{std::format("unsupported content type '{}'", m_content_type)};
    }

    [[nodiscard]] static std::unexpected<std::string> unsupported_encode_value(std::string_view media_type)
    {
        return std::unexpected{std::format("type is not supported by format '{}'", media_type)};
    }

    [[nodiscard]] static std::unexpected<std::string> unsupported_decode_value(std::string_view media_type)
    {
        return std::unexpected{std::format("type is not supported by format '{}'", media_type)};
    }

    template<typename U>
    [[nodiscard]] static consteval bool is_csv_row_container()
    {
        if constexpr (glz::writable_array_t<U>) {
            using V = typename U::value_type;
            return glz::glaze_object_t<V> || glz::reflectable<V>;
        } else {
            return false;
        }
    }

    template<typename U>
    [[nodiscard]] static consteval bool is_csv_column_object()
    {
        if constexpr (glz::glaze_object_t<U> || glz::reflectable<U>) {
            return []<std::size_t... I>(std::index_sequence<I...>) {
                return sizeof...(I) > 0 &&
                       ((glz::writable_array_t<std::remove_cvref_t<glz::refl_t<U, I>>>) && ...);
            }(std::make_index_sequence<glz::reflect<U>::size>{});
        } else {
            return false;
        }
    }

    template<typename T>
    [[nodiscard]] static consteval bool is_csv_supported()
    {
        using U = std::remove_cvref_t<T>;
        if constexpr (requires { typename U::value_type; }) {
            return is_csv_row_container<U>();
        } else {
            return is_csv_column_object<U>();
        }
    }

    std::string m_content_type{};
};

} // namespace serde
