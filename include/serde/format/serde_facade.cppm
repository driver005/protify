module;
#include <congelado/c_plugin.h>
#include <rfl/json.hpp>
export module serde:serde_facade;

import std;
import interfaces;
import serde_core;
import plugin_register;

export namespace serde {

/**
 * @brief Dynamic reflected-value type every format plugin's encode/decode crosses the ABI as.
 * @note Re-exported from `interfaces::Value`; `serde` imports `interfaces`, never the reverse.
 */
using Value = interfaces::Value;

/**
 * @brief Finds the serde-format handle for `content_type` in the global registry.
 * @param content_type the wire content-type to match, e.g. `"application/json"`.
 * @return the matching format, or `nullptr` when no loaded plugin registered for it.
 */
[[nodiscard]] inline interfaces::ISerdeFormat*
find_serde_format(std::string_view content_type) noexcept
{
    for (void* handle:
         plugin::PluginRegister::instance().all_with_capability(CONGELADO_CAP_SERDE)) {
        auto* format = static_cast<interfaces::ISerdeFormat*>(handle);
        if (format != nullptr && format->content_type() == content_type) {
            return format;
        }
    }
    return nullptr;
}

// ─── SerBase / Ser ────────────────────────────────────────────────────────────
//
// Runtime wire-format dispatch. Reads the Accept / Content-Type header value and dispatches
// to whatever format plugin is registered in the global plugin::PluginRegister for it — no plugin
// loaded for that content-type means the format genuinely isn't available, no silent fallback.
//
// To add a new wire format: ship a plugin implementing interfaces::ISerdeFormat; nothing to
// change here.

class Ser
{
    /**
     * @brief Converts a string into the byte vector the transport layer actually wants.
     * @param str the string to convert.
     * @return `str`'s bytes, one `std::byte` per char, in order.
     */
    [[nodiscard]] static std::vector<std::byte> to_bytes(std::string_view str)
    {
        std::vector<std::byte> bytes(str.size());
        std::ranges::transform(
            str,
            bytes.begin(),
            [](char character) noexcept
            {
                return std::byte(character);
            }
        );
        return bytes;
    }

    /**
     * @brief Parses text into a field's `VT`, one primitive at a time.
     * @note Strings pass through, bools accept "true"/"1", integrals use `std::from_chars`.
     * @tparam VT the field's declared value type.
     * @param text the raw string to parse.
     * @return the parsed value, or an error if `text` does not parse as `VT`.
     */
    template<typename VT>
    [[nodiscard]] static std::expected<VT, std::string> field_from_string(std::string_view text)
    {
        if constexpr (std::same_as<VT, std::string>) {
            return std::string{text};
        } else if constexpr (std::same_as<VT, bool>) {
            return text == "true" || text == "1";
        } else if constexpr (std::is_integral_v<VT>) {
            VT parsed{};
            auto result = std::from_chars(text.data(), text.data() + text.size(), parsed);
            if (result.ec != std::errc{}) {
                return std::unexpected{std::format("cannot parse '{}' as a number", text)};
            }
            return parsed;
        } else if constexpr (requires {
                                 typename VT::value_type;
                             } && std::same_as<VT, std::optional<typename VT::value_type>>) {
            auto inner = field_from_string<typename VT::value_type>(text);
            if (!inner) {
                return std::unexpected{inner.error()};
            }
            return VT{std::move(*inner)};
        } else {
            return std::unexpected{"unsupported field type for from_map"};
        }
    }

public:
    /**
     * @brief Runs every `FieldOptions` validation rule on `value`.
     * @note Deduced return type; the definition lives in :serializer to avoid importing :error.
     */
    template<typename T>
    [[nodiscard]] static auto validate(const T& value);

    /**
     * @brief Serializes a value to bytes via the format plugin registered for `accept`.
     * @note Any `T` works: `rfl::to_generic` reduces it before the plugin's `encode` sees it.
     * @tparam T the type being encoded.
     * @param accept the requested content-type, e.g. an Accept header value.
     * @param value the instance to serialize.
     * @warning No JSON fallback; an unregistered `accept` yields an error payload instead.
     * @return the encoded bytes, or an error payload if no format matches or `encode` fails.
     */
    template<typename T>
    [[nodiscard]] static std::vector<std::byte> serialize(std::string_view accept, const T& value)
    {
        auto* format = find_serde_format(accept);
        if (format == nullptr) {
            return serialize_error(accept, std::format("no format plugin loaded for '{}'", accept));
        }
        auto encoded = format->encode(rfl::to_generic(value));
        if (!encoded) {
            return serialize_error(accept, encoded.error());
        }
        return to_bytes(*encoded);
    }

    /**
     * @brief Deserializes raw bytes into `T` via the format registered for `content_type`.
     * @tparam T the type being decoded into.
     * @param content_type the wire content-type that picks which format's `decode` runs.
     * @param data the raw encoded bytes or text to decode.
     * @warning No fallback: an unloaded plugin is a clean error, never a guess.
     * @return the decoded `T`, or an error describing the failure.
     */
    template<typename T>
    [[nodiscard]] static std::expected<T, std::string>
    deserialize(std::string_view content_type, std::string_view data)
    {
        auto* format = find_serde_format(content_type);
        if (format == nullptr) {
            return std::unexpected{std::format("no format plugin loaded for '{}'", content_type)};
        }
        auto decoded = format->decode(data);
        if (!decoded) {
            return std::unexpected{decoded.error()};
        }
        auto result = rfl::from_generic<T>(*decoded);
        if (!result) {
            return std::unexpected{std::string{result.error().what()}};
        }
        return *result;
    }

    /**
     * @brief Deserializes a flat `string->string` map into `T`, field by field.
     * @note Missing keys leave fields default-constructed; an unparseable value is a hard error.
     * @tparam T an `ISerializable` type.
     * @param input the flat key/value map to pull fields from.
     * @return the populated `T`, or the first field-parse error.
     */
    template<ISerializable T>
    [[nodiscard]] static std::expected<T, std::string>
    from_map(const std::unordered_map<std::string, std::string>& input)
    {
        T value{};
        std::string error;
        std::apply(
            [&](auto... fields)
            {
                (
                    [&]
                    {
                        if (!error.empty()) {
                            return;
                        }
                        using Fd = decltype(fields);
                        auto found = input.find(std::string{Fd::name.string_view()});
                        if (found == input.end()) {
                            return;
                        }
                        auto parsed = field_from_string<typename Fd::ValueType>(found->second);
                        if (!parsed) {
                            error = std::format(
                                "field '{}': {}",
                                Fd::name.string_view(),
                                parsed.error()
                            );
                            return;
                        }
                        serde::FieldAccess::set<Fd>(value, std::move(*parsed));
                    }(),
                    ...);
            },
            Serializable<T>::fields()
        );
        if (!error.empty()) {
            return std::unexpected{error};
        }
        return value;
    }

    /**
     * @brief Decodes a dynamic `Value` into `T` via `rfl::from_generic`.
     * @note Real conversion, not string coercion: ints, bools, objects, and arrays all work.
     * @tparam T an `ISerializable` type.
     * @param value the dynamic value to decode.
     * @return the populated `T`, or an error if the shape does not match.
     */
    template<typename T>
    [[nodiscard]] static std::expected<T, std::string> from_value(const Value& value)
    {
        auto result = rfl::from_generic<T>(value);
        if (!result) {
            return std::unexpected{std::string{result.error().what()}};
        }
        return *result;
    }

    /**
     * @brief Decodes raw bytes into the dynamic `Value` tree, skipping typed conversion.
     * @note For unknown-shape documents such as OpenAPI specs.
     * @param content_type the wire content-type that picks which format's `decode` runs.
     * @param data the raw encoded bytes or text to decode.
     * @warning Same no-fallback rule as `deserialize`: an unloaded plugin is an error.
     * @return the decoded tree, or an error if no format matches or `decode` fails.
     */
    [[nodiscard]] static std::expected<Value, std::string>
    decode_generic(std::string_view content_type, std::string_view data)
    {
        auto* format = find_serde_format(content_type);
        if (format == nullptr) {
            return std::unexpected{std::format("no format plugin loaded for '{}'", content_type)};
        }
        return format->decode(data);
    }

    /**
     * @brief JSON-encodes `value` directly, no plugin lookup and no `accept`.
     * @note For internal storage uses that need JSON specifically, not content negotiation.
     * @tparam T the type being encoded.
     * @param value the instance to encode.
     * @return the JSON-encoded string.
     */
    template<typename T>
    [[nodiscard]] static std::string encode_json(const T& value)
    {
        return rfl::json::write(value);
    }

    /**
     * @brief Wraps an error message as a minimal `{"error":"..."}` JSON payload.
     * @note Hand-formatted so it works even when no format plugin is loaded.
     * @param message the error text to embed.
     * @warning No escaping: a quote or control character in `message` breaks the JSON.
     * @return the encoded error payload as bytes.
     */
    [[nodiscard]] static std::vector<std::byte>
    serialize_error(std::string_view /*accept*/, std::string_view message)
    {
        return to_bytes(std::format(R"({{"error":"{}"}})", message));
    }

    /**
     * @brief Passes `data` straight through to bytes, no encoding applied.
     * @param data the pre-encoded text to pass through untouched.
     * @return `data`'s bytes, unchanged.
     */
    [[nodiscard]] static std::vector<std::byte>
    serialize_raw(std::string_view /*accept*/, std::string_view data)
    {
        return to_bytes(data);
    }
};

/**
 * @brief Rejects requests whose content types no registered format can handle.
 * @note Inbound body: unregistered `Content-Type` gets 415.
 * @note Outbound: unregistered `Accept` gets 406; wildcard `* / *` also fails.
 * @note Must be a plain function pointer; it reads the global registry.
 * @param req the inbound request; headers and body are read.
 * @param res set to 415/406 with an error body on rejection.
 * @param next continuation into dispatch; called only on the accept path.
 * @param send response-completion callback; called only on a rejection.
 */
inline void content_negotiation_middleware(
    interfaces::io::IRequest& req,
    interfaces::io::IResponse& res,
    interfaces::NextFn&& next,
    std::function<void()> send
)
{
    // inbound body format — only meaningful when there actually is a body to parse
    auto content_type = req.find_header("content-type");
    if (!req.get_body().empty() && find_serde_format(content_type) == nullptr) {
        res.set_body(
            Ser::serialize_error(
                content_type,
                std::format("no serde format registered for Content-Type '{}'", content_type)
            )
        );
        res.set_status(interfaces::io::types::Status::UNSUPPORTED_MEDIA_TYPE);
        send();
        return;
    }

    // outbound response format
    auto accept = req.find_header("accept");
    if (find_serde_format(accept) == nullptr) {
        res.set_body(
            Ser::serialize_error(
                accept,
                std::format("no serde format registered for Accept '{}'", accept)
            )
        );
        res.set_status(interfaces::io::types::Status::NOT_ACCEPTABLE);
        send();
        return;
    }

    next(req, res, std::move(send));
}

} // namespace serde
