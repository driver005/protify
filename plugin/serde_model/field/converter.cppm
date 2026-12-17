module;

#define UUID_SYSTEM_GENERATOR
#include <rfl.hpp>
#include <rfl/enums.hpp>
#include <simdjson.h>
#include <toml++/toml.hpp>
#include <uuid.h>

export module serde_model:field_converter;

import std;
import serde_core;

// ─── Forward declaration of TomlParser::from_toml_impl ───────────────────────

export namespace serde {
class TomlParser
{
public:
    /**
     * @brief Fills every reflected field of `T` from a parsed TOML table.
     * @note Declared here so `FieldConverter` can call it before its definition exists.
     * @tparam T the serializable type being populated.
     * @param table the parsed TOML table to read fields from.
     * @return success, or an error the moment a field fails to extract.
     */
    template<ISerializable T>
    static std::expected<void, std::string> from_toml_impl(const toml::table& table, T& object);
};
} // namespace serde

// Forward-declare so FieldConverter<ISerializable>::from_simdjson can call it via
// qualified lookup (phase-1). Definition is in export namespace simdjson below.
export namespace simdjson {
/**
 * @brief ADL entry point deserializing an `ISerializable` `T` from a simdjson value.
 * @note A free function by simdjson's contract, the one allowed exception to the rule.
 * @tparam V the simdjson value-like type being read from.
 * @tparam T the serializable type being deserialized into.
 * @param json_value the simdjson value to read.
 * @param object the object to populate in place.
 * @return a simdjson error code, SUCCESS when every field decoded.
 */
template<typename V, serde::ISerializable T>
error_code tag_invoke(deserialize_tag tag, V& json_value, T& object);
} // namespace simdjson

// ─── FieldConverter<VT> primary + concrete specializations ───────────────────

export namespace serde {

template<typename VT>
class FieldConverter
{
public:
    using rfl_type = VT;

    /**
     * @brief Reads a field via simdjson's own generic `get(out)`.
     * @param json_value the simdjson value to read from.
     * @param out the destination for the decoded value.
     * @return a simdjson error code, SUCCESS on a clean decode.
     */
    static simdjson::error_code from_simdjson(simdjson::ondemand::value& json_value, VT& out)
    {
        return json_value.get(out);
    }

    /**
     * @brief Reads a field from TOML via toml++'s generic `value<VT>()`.
     * @param table the TOML table to read from.
     * @param field_name the key to look up.
     * @return the value, or an error if it is missing or has the wrong TOML type.
     */
    static std::expected<VT, std::string>
    from_toml(const toml::table& table, std::string_view field_name)
    {
        // toml++'s generic value<VT>() covers the lookup + type-conversion in one shot — a
        // missing key and a wrong-typed value both land here as a single failure mode.
        auto toml_value =
            table[field_name]
                .value<VT>(); // FIXME(clang-tidy): unchecked operator[], consider .at()
        if (!toml_value) {
            return std::unexpected{std::format("missing or invalid field '{}'", field_name)};
        }
        return *toml_value;
    }

    /**
     * @brief Converts `VT` to its rfl form; identity for the generic case.
     * @param value the value to convert.
     * @return `value`, unchanged.
     */
    static rfl_type to_rfl(const VT& value)
    {
        return value;
    }

    /**
     * @brief Converts an rfl value back to `VT`; identity for the generic case.
     * @param value the rfl-side value to convert.
     * @return `value`, unchanged.
     */
    static VT from_rfl(const rfl_type& value)
    {
        return value;
    }
};

// ─── uint32_t ─────────────────────────────────────────────────────────────────

template<>
class FieldConverter<std::uint32_t>
{
public:
    using rfl_type = std::uint32_t;

    /**
     * @brief Converts a uint32 by way of uint64, simdjson's native integer width.
     * @warning The narrowing cast is silent: values above `UINT32_MAX` truncate without error.
     * @param json_value the simdjson value to read from.
     * @param out the destination for the decoded value.
     * @return a simdjson error code, SUCCESS on a clean decode.
     */
    static simdjson::error_code
    from_simdjson(simdjson::ondemand::value& json_value, std::uint32_t& out)
    {
        // simdjson has no get_uint32 — pull the native uint64 first.
        std::uint64_t tmp{};
        if (auto ec = json_value.get_uint64().get(tmp); ec) {
            return ec;
        }
        // Then narrow, silently, as written — no range check before the truncation.
        out = static_cast<std::uint32_t>(tmp);
        return simdjson::SUCCESS;
    }

    /**
     * @brief Reads a uint32 from TOML via `int64_t`, toml++'s only integer type.
     * @warning Same silent narrowing as `from_simdjson`: no range check before the cast.
     * @param table the TOML table to read from.
     * @param field_name the key to look up.
     * @return the value, or an error if the field is missing.
     */
    static std::expected<std::uint32_t, std::string>
    from_toml(const toml::table& table, std::string_view field_name)
    {
        // toml++ only does signed ints — read as int64_t first, same detour as from_simdjson.
        auto toml_value = table[field_name].value<std::int64_t>(); // FIXME(clang-tidy): unchecked
                                                                   // operator[], consider .at()
        if (!toml_value) {
            return std::unexpected{std::format("missing field '{}'", field_name)};
        }
        // Same silent narrowing here too, no range check before the cast.
        return static_cast<std::uint32_t>(*toml_value);
    }

    /**
     * @brief Converts a uint32 to its rfl form; identity here.
     * @param value the value to convert.
     * @return `value`, unchanged.
     */
    static std::uint32_t to_rfl(std::uint32_t value)
    {
        return value;
    }

    /**
     * @brief Converts an rfl uint32 back; identity here.
     * @param value the rfl-side value to convert.
     * @return `value`, unchanged.
     */
    static std::uint32_t from_rfl(std::uint32_t value)
    {
        return value;
    }
};

// ─── Enum types ───────────────────────────────────────────────────────────────

/**
 * @brief Converter for every enum, round-tripping names rather than integers.
 * @tparam E the enum type; constrained to `std::is_enum_v<E>`.
 */
template<typename E>
    requires std::is_enum_v<E>
class FieldConverter<E>
{
public:
    using rfl_type = E;

    /**
     * @brief Reads an enum from a JSON string by enumerator name.
     * @warning An unknown name maps to `INCORRECT_TYPE`, same code as a type mismatch.
     * @param json_value the simdjson value to read; must hold a JSON string.
     * @param out the destination for the decoded enum.
     * @return a simdjson error code, SUCCESS on a clean decode.
     */
    static simdjson::error_code from_simdjson(simdjson::ondemand::value& json_value, E& out)
    {
        // Enums always ride the wire as their name string, never a raw integer.
        std::string_view string_value;
        if (auto ec = json_value.get_string().get(string_value); ec) {
            return ec;
        }
        // Map the name back to its enumerator — an unknown name folds into the same generic
        // INCORRECT_TYPE a genuinely wrong JSON type would produce, no distinct error here.
        auto result = rfl::string_to_enum<E>(std::string{string_value});
        if (!result) {
            return simdjson::INCORRECT_TYPE;
        }
        out = *result;
        return simdjson::SUCCESS;
    }

    /**
     * @brief Reads an enum from a TOML string by enumerator name.
     * @param table the TOML table to read from.
     * @param field_name the key to look up.
     * @return the enum, or an error naming a missing field or unknown enumerator.
     */
    static std::expected<E, std::string>
    from_toml(const toml::table& table, std::string_view field_name)
    {
        auto string_value = table[field_name].value<std::string>(); // FIXME(clang-tidy): unchecked
                                                                    // operator[], consider .at()
        if (!string_value) {
            return std::unexpected{std::format("missing field '{}'", field_name)};
        }
        // Same name-based mapping as from_simdjson, but this path actually names the bad
        // value in the error instead of collapsing to a generic error code.
        auto result = rfl::string_to_enum<E>(*string_value);
        if (!result) {
            return std::unexpected{
                std::format("invalid enum '{}' for field '{}'", *string_value, field_name)
            };
        }
        return *result;
    }

    /**
     * @brief Converts an enum to its rfl form; identity, rfl maps the name itself.
     * @param value the value to convert.
     * @return `value`, unchanged.
     */
    static E to_rfl(const E& value)
    {
        return value;
    }

    /**
     * @brief Converts an rfl enum back; identity here.
     * @param value the rfl-side value to convert.
     * @return `value`, unchanged.
     */
    static E from_rfl(const E& value)
    {
        return value;
    }
};

// ─── uuids::uuid ──────────────────────────────────────────────────────────────

template<>
class FieldConverter<uuids::uuid>
{
public:
    using rfl_type = std::string;

    /**
     * @brief Reads a UUID from a JSON string via `uuids::uuid::from_string`.
     * @param json_value the simdjson value to read; must hold a JSON string.
     * @param out the destination for the decoded UUID.
     * @return a simdjson error code, INCORRECT_TYPE when the string is not a UUID.
     */
    static simdjson::error_code
    from_simdjson(simdjson::ondemand::value& json_value, uuids::uuid& out)
    {
        // Must be a JSON string first — no string, no UUID to even attempt parsing.
        std::string_view string_value;
        if (auto ec = json_value.get_string().get(string_value); ec) {
            return ec;
        }
        // Then validate it actually parses as a UUID before accepting it.
        auto id = uuids::uuid::from_string(string_value);
        if (!id) {
            return simdjson::INCORRECT_TYPE;
        }
        out = *id;
        return simdjson::SUCCESS;
    }

    /**
     * @brief Reads a UUID from a TOML string.
     * @param table the TOML table to read from.
     * @param field_name the key to look up.
     * @return the UUID, or an error if the field is missing or unparseable.
     */
    static std::expected<uuids::uuid, std::string>
    from_toml(const toml::table& table, std::string_view field_name)
    {
        // Missing field is a hard error here — no silent nullopt fallback for a required UUID.
        auto string_value = table[field_name].value<std::string>(); // FIXME(clang-tidy): unchecked
                                                                    // operator[], consider .at()
        if (!string_value) {
            return std::unexpected{std::format("missing field '{}'", field_name)};
        }
        // Present but unparseable is a distinct, named error.
        auto id = uuids::uuid::from_string(*string_value);
        if (!id) {
            return std::unexpected{std::format("invalid UUID for field '{}'", field_name)};
        }
        return *id;
    }

    /**
     * @brief Converts a UUID to its canonical string form.
     * @param value the UUID to convert.
     * @return the canonical string.
     */
    static std::string to_rfl(const uuids::uuid& value)
    {
        return uuids::to_string(value);
    }

    /**
     * @brief Converts an rfl string back to a UUID.
     * @warning An invalid string degrades to a nil UUID instead of erroring.
     * @param str the string to parse.
     * @return the parsed UUID, or a nil UUID when parsing fails.
     */
    static uuids::uuid from_rfl(const std::string& str)
    {
        return uuids::uuid::from_string(str).value_or(uuids::uuid{});
    }
};

// ─── std::optional<uuids::uuid> ───────────────────────────────────────────────

template<>
class FieldConverter<std::optional<uuids::uuid>>
{
public:
    using rfl_type = std::optional<std::string>;

    /**
     * @brief Reads an optional UUID; JSON `null` becomes `nullopt`.
     * @param json_value the simdjson value to read from.
     * @param out the destination for the decoded value.
     * @return a simdjson error code, INCORRECT_TYPE for a non-UUID string.
     */
    static simdjson::error_code
    from_simdjson(simdjson::ondemand::value& json_value, std::optional<uuids::uuid>& out)
    {
        // Null short-circuits straight to nullopt — everything past this point assumes a
        // present, string-typed value.
        if (json_value.is_null()) {
            out = std::nullopt;
            return simdjson::SUCCESS;
        }
        std::string_view string_value;
        if (auto ec = json_value.get_string().get(string_value); ec) {
            return ec;
        }
        auto id = uuids::uuid::from_string(string_value);
        if (!id) {
            return simdjson::INCORRECT_TYPE;
        }
        out = *id;
        return simdjson::SUCCESS;
    }

    /**
     * @brief Reads an optional UUID from TOML.
     * @note A missing field is `nullopt`; a present but unparseable string is an error.
     * @param table the TOML table to read from.
     * @param field_name the key to look up.
     * @return the value, or an error for an invalid UUID string.
     */
    static std::expected<std::optional<uuids::uuid>, std::string>
    from_toml(const toml::table& table, std::string_view field_name)
    {
        // Unlike the non-optional UUID, a missing field here is not an error — it just reads
        // as absent, same as an explicit nullopt.
        auto string_value = table[field_name].value<std::string>(); // FIXME(clang-tidy): unchecked
                                                                    // operator[], consider .at()
        if (!string_value) {
            return std::nullopt;
        }
        // Present but unparseable still errors hard, though.
        auto id = uuids::uuid::from_string(*string_value);
        if (!id) {
            return std::unexpected{std::format("invalid UUID for field '{}'", field_name)};
        }
        return *id;
    }

    /**
     * @brief Converts an optional UUID to an optional string.
     * @param value the optional UUID to convert.
     * @return `nullopt` if empty, else its canonical string form.
     */
    static rfl_type to_rfl(const std::optional<uuids::uuid>& value)
    {
        // No value, no string — everything else delegates to the canonical stringify.
        if (!value) {
            return std::nullopt;
        }
        return uuids::to_string(*value);
    }

    /**
     * @brief Converts an optional string back to an optional UUID.
     * @warning Same nil-UUID fallback as the non-optional version: bad input fails silently.
     * @param str the optional string to parse.
     * @return `nullopt` when empty, else the parsed UUID or a nil one.
     */
    static std::optional<uuids::uuid> from_rfl(const rfl_type& str)
    {
        // No string in, no UUID out.
        if (!str) {
            return std::nullopt;
        }
        // A present-but-invalid string quietly degrades to a nil UUID rather than propagating
        // an error — matches the non-optional from_rfl's silent-fallback behavior.
        return uuids::uuid::from_string(*str).value_or(uuids::uuid{});
    }
};

// ─── std::chrono::system_clock::time_point ───────────────────────────────────

using TP = std::chrono::system_clock::time_point;

template<>
class FieldConverter<TP>
{
public:
    using rfl_type = std::int64_t;

    /**
     * @brief Reads a time_point as milliseconds since the epoch.
     * @param json_value the simdjson value to read; must hold a JSON integer.
     * @param out the destination for the decoded time_point.
     * @return a simdjson error code, SUCCESS on a clean decode.
     */
    static simdjson::error_code from_simdjson(simdjson::ondemand::value& json_value, TP& out)
    {
        // Pull the raw millisecond count off the wire first...
        std::int64_t milliseconds{};
        if (auto ec = json_value.get_int64().get(milliseconds); ec) {
            return ec;
        }
        // ...then rebuild the time_point from it.
        out = TP{std::chrono::milliseconds{milliseconds}};
        return simdjson::SUCCESS;
    }

    /**
     * @brief Reads a time_point from TOML as an int64 millisecond count.
     * @note Not toml++'s native `toml::date_time`; a plain int64 by convention.
     * @param table the TOML table to read from.
     * @param field_name the key to look up.
     * @return the time_point, or an error if the field is missing.
     */
    static std::expected<TP, std::string>
    from_toml(const toml::table& table, std::string_view field_name)
    {
        // Read as a plain int64 by convention — this is NOT toml++'s native date_time type.
        auto milliseconds = table[field_name].value<std::int64_t>(); // FIXME(clang-tidy): unchecked
                                                                     // operator[], consider .at()
        if (!milliseconds) {
            return std::unexpected{std::format("missing field '{}'", field_name)};
        }
        return TP{std::chrono::milliseconds{*milliseconds}};
    }

    /**
     * @brief Converts a time_point to a millisecond count.
     * @param value the time_point to convert.
     * @return the epoch offset in whole milliseconds.
     */
    static std::int64_t to_rfl(const TP& value)
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(value.time_since_epoch())
            .count();
    }

    /**
     * @brief Converts a millisecond count back to a time_point.
     * @param milliseconds the epoch offset in milliseconds.
     * @return the reconstructed time_point.
     */
    static TP from_rfl(std::int64_t milliseconds)
    {
        return TP{std::chrono::milliseconds{milliseconds}};
    }
};

// ─── std::optional<time_point> ────────────────────────────────────────────────

template<>
class FieldConverter<std::optional<TP>>
{
public:
    using rfl_type = std::optional<std::int64_t>;

    /**
     * @brief Reads an optional time_point; JSON `null` becomes `nullopt`.
     * @param json_value the simdjson value to read from.
     * @param out the destination for the decoded value.
     * @return a simdjson error code, SUCCESS whether set or empty.
     */
    static simdjson::error_code
    from_simdjson(simdjson::ondemand::value& json_value, std::optional<TP>& out)
    {
        // Null maps straight to nullopt, no int parsing attempted.
        if (json_value.is_null()) {
            out = std::nullopt;
            return simdjson::SUCCESS;
        }
        // Otherwise same millisecond-count decode as the non-optional TP.
        std::int64_t milliseconds{};
        if (auto ec = json_value.get_int64().get(milliseconds); ec) {
            return ec;
        }
        out = TP{std::chrono::milliseconds{milliseconds}};
        return simdjson::SUCCESS;
    }

    /**
     * @brief Reads an optional time_point from TOML.
     * @note A missing field is `nullopt`, unlike the non-optional converter.
     * @param table the TOML table to read from.
     * @param field_name the key to look up.
     * @return the value, or `nullopt` when the field is absent.
     */
    static std::expected<std::optional<TP>, std::string>
    from_toml(const toml::table& table, std::string_view field_name)
    {
        // A missing field maps to nullopt here — no hard error, unlike non-optional TP's
        // from_toml.
        auto milliseconds = table[field_name].value<std::int64_t>(); // FIXME(clang-tidy): unchecked
                                                                     // operator[], consider .at()
        if (!milliseconds) {
            return std::nullopt;
        }
        return TP{std::chrono::milliseconds{*milliseconds}};
    }

    /**
     * @brief Converts an optional time_point to an optional millisecond count.
     * @param value the optional time_point to convert.
     * @return `nullopt` if empty, else its epoch offset in whole milliseconds.
     */
    static rfl_type to_rfl(const std::optional<TP>& value)
    {
        // Empty stays empty; otherwise reduce to whole milliseconds since epoch.
        if (!value) {
            return std::nullopt;
        }
        return std::chrono::duration_cast<std::chrono::milliseconds>(value->time_since_epoch())
            .count();
    }

    /**
     * @brief Converts an optional millisecond count back to an optional time_point.
     * @param milliseconds the optional epoch offset in milliseconds.
     * @return `nullopt` if empty, else the reconstructed time_point.
     */
    static std::optional<TP> from_rfl(const rfl_type& milliseconds)
    {
        // Mirror to_rfl's empty check, then rebuild the time_point from the raw count.
        if (!milliseconds) {
            return std::nullopt;
        }
        return TP{std::chrono::milliseconds{*milliseconds}};
    }
};

// ─── std::vector<std::string> ─────────────────────────────────────────────────

template<>
class FieldConverter<std::vector<std::string>>
{
public:
    using rfl_type = std::vector<std::string>;

    /**
     * @brief Reads a string array, refusing any non-string element.
     * @param json_value the simdjson value to read; must hold a JSON array.
     * @param out the destination vector, appended to and not cleared first.
     * @return a simdjson error code, propagating the first element error.
     */
    static simdjson::error_code
    from_simdjson(simdjson::ondemand::value& json_value, std::vector<std::string>& out)
    {
        // Must actually be a JSON array before iterating it.
        simdjson::ondemand::array json_array;
        if (auto ec = json_value.get_array().get(json_array); ec) {
            return ec;
        }
        // Every element must itself be a string — mixed-type arrays bail on the first mismatch.
        for (auto element: json_array) {
            simdjson::ondemand::value element_value;
            if (auto ec = element.get(element_value); ec) {
                return ec;
            }
            std::string_view string_value;
            if (auto ec = element_value.get_string().get(string_value); ec) {
                return ec;
            }
            out.emplace_back(string_value);
        }
        return simdjson::SUCCESS;
    }

    /**
     * @brief Reads a string array from a TOML array.
     * @note A missing array yields an empty vector; a non-string element is an error.
     * @param table the TOML table to read from.
     * @param field_name the key to look up.
     * @return the elements in order, or the first element error.
     */
    static std::expected<std::vector<std::string>, std::string>
    from_toml(const toml::table& table, std::string_view field_name)
    {
        // Missing array is treated as empty, not an error — inconsistent with most other
        // from_toml's in this file, which treat a missing field as a hard failure.
        const auto* toml_array =
            table[field_name].as_array(); // FIXME(clang-tidy): unchecked operator[], consider .at()
        if (toml_array == nullptr) {
            return std::vector<std::string>{};
        }
        std::vector<std::string> result;
        result.reserve(toml_array->size());
        // But once present, every element must actually be a string — no exceptions there.
        for (const auto& element: *toml_array) {
            auto string_value = element.value<std::string>();
            if (!string_value) {
                return std::unexpected{std::format("element of '{}' must be a string", field_name)};
            }
            result.push_back(std::move(*string_value));
        }
        return result;
    }

    /**
     * @brief Converts a string vector to its rfl form; identity here.
     * @param value the vector to convert.
     * @return `value`, unchanged.
     */
    static rfl_type to_rfl(const std::vector<std::string>& value)
    {
        return value;
    }

    /**
     * @brief Converts an rfl string vector back; identity here.
     * @param value the rfl-side vector to convert.
     * @return `value`, unchanged.
     */
    static std::vector<std::string> from_rfl(const rfl_type& value)
    {
        return value;
    }
};

// ─── std::optional<std::string> ───────────────────────────────────────────────

template<>
class FieldConverter<std::optional<std::string>>
{
public:
    using rfl_type = std::optional<std::string>;

    /**
     * @brief Reads an optional string; JSON `null` becomes `nullopt`.
     * @param json_value the simdjson value to read from.
     * @param out the destination for the decoded value.
     * @return a simdjson error code, propagating a non-string value's error.
     */
    static simdjson::error_code
    from_simdjson(simdjson::ondemand::value& json_value, std::optional<std::string>& out)
    {
        // Null maps to nullopt straight away.
        if (json_value.is_null()) {
            out = std::nullopt;
            return simdjson::SUCCESS;
        }
        // Anything else must be a JSON string.
        std::string_view string_value;
        if (auto ec = json_value.get_string().get(string_value); ec) {
            return ec;
        }
        out = std::string{string_value};
        return simdjson::SUCCESS;
    }

    /**
     * @brief Reads an optional string from TOML.
     * @note A missing key and a wrong-typed value both collapse to `nullopt`.
     * @param table the TOML table to read from.
     * @param field_name the key to look up.
     * @return the value, or `nullopt` when absent or not a TOML string.
     */
    static std::expected<std::optional<std::string>, std::string>
    from_toml(const toml::table& table, std::string_view field_name)
    {
        // A missing key and a wrong-typed value both quietly resolve to nullopt here — no
        // distinction made between the two.
        auto string_value = table[field_name].value<std::string>(); // FIXME(clang-tidy): unchecked
                                                                    // operator[], consider .at()
        if (!string_value) {
            return std::nullopt;
        }
        return *string_value;
    }

    /**
     * @brief Converts an optional string to its rfl form; identity here.
     * @param value the optional string to convert.
     * @return `value`, unchanged.
     */
    static rfl_type to_rfl(const std::optional<std::string>& value)
    {
        return value;
    }

    /**
     * @brief Converts an rfl optional string back; identity here.
     * @param value the rfl-side optional string to convert.
     * @return `value`, unchanged.
     */
    static std::optional<std::string> from_rfl(const rfl_type& value)
    {
        return value;
    }
};

// ─── std::unordered_map<std::string, std::string> ────────────────────────────

template<>
class FieldConverter<std::unordered_map<std::string, std::string>>
{
public:
    using rfl_type = std::map<std::string, std::string>;

    /**
     * @brief Reads a string-to-string map from a JSON object.
     * @param json_value the simdjson value to read; must hold a JSON object.
     * @param out the destination map, populated without being cleared first.
     * @return a simdjson error code, propagating the first key or value error.
     */
    static simdjson::error_code from_simdjson(
        simdjson::ondemand::value& json_value,
        std::unordered_map<std::string, std::string>& out
    )
    {
        // Must be a JSON object before iterating its key/value pairs.
        simdjson::ondemand::object json_object;
        if (auto ec = json_value.get_object().get(json_object); ec) {
            return ec;
        }
        // Every key becomes a map key; every value must itself be a JSON string.
        for (auto field: json_object) {
            std::string_view key;
            std::string_view string_value;
            if (auto ec = field.unescaped_key().get(key); ec) {
                return ec;
            }
            if (auto ec = field.value().get_string().get(string_value); ec) {
                return ec;
            }
            out.emplace(key, string_value);
        }
        return simdjson::SUCCESS;
    }

    /**
     * @brief Reads a string-to-string map from a TOML sub-table.
     * @note A missing sub-table yields an empty map; a non-string value is an error.
     * @param table the TOML table to read from.
     * @param field_name the key to look up.
     * @return the map, or the first non-string value error.
     */
    static std::expected<std::unordered_map<std::string, std::string>, std::string>
    from_toml(const toml::table& table, std::string_view field_name)
    {
        // No sub-table at all is just an empty map, no error — same missing-is-empty
        // convention as the vector<string> specialization above.
        const auto* sub_table =
            table[field_name].as_table(); // FIXME(clang-tidy): unchecked operator[], consider .at()
        if (sub_table == nullptr) {
            return std::unordered_map<std::string, std::string>{};
        }
        std::unordered_map<std::string, std::string> result;
        // Every value under the sub-table must be a string, though, no exceptions there.
        for (auto&& [key, value]: *sub_table) {
            auto string_value = value.value<std::string>();
            if (!string_value) {
                return std::unexpected{std::format("value in '{}' must be a string", field_name)};
            }
            result.emplace(std::string{key.str()}, std::move(*string_value));
        }
        return result;
    }

    /**
     * @brief Converts to an ordered `std::map`, since rfl wants deterministic key order.
     * @param value the unordered_map to convert.
     * @return an ordered map with the same key/value pairs.
     */
    static rfl_type to_rfl(const std::unordered_map<std::string, std::string>& value)
    {
        return rfl_type{value.begin(), value.end()};
    }

    /**
     * @brief Converts an ordered map back to an `unordered_map`.
     * @param map the ordered map to convert.
     * @return the same pairs, order no longer guaranteed.
     */
    static std::unordered_map<std::string, std::string> from_rfl(const rfl_type& map)
    {
        return {map.begin(), map.end()};
    }
};

} // namespace serde
