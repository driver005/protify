module;

#define UUID_SYSTEM_GENERATOR
#include <rfl.hpp>
#include <rfl/enums.hpp>
#include <simdjson.h>
#include <toml++/toml.hpp>
#include <uuid.h>

export module serde_model:converters;

import std;
import serde_core;
import :field_converter;
import :named_tuple;

// ─── Per-field helpers + from_toml_impl + rfl_build_from ─────────────────────

namespace serde {

/**
 * @brief Extracts one field from a simdjson object and writes it onto `out`.
 * @tparam Fd the FieldDesc naming which field to extract.
 * @param json_object the simdjson object to look the field up in.
 * @param out the object to mutate with the extracted field.
 * @note A missing field is SUCCESS, not an error; absent JSON keys are tolerated.
 * @return a simdjson error code, SUCCESS when absent or cleanly decoded.
 */
template<typename Fd>
simdjson::error_code extract_simdjson_field(
    simdjson::ondemand::object& json_object,
    typename Fd::ClassType& out,
    Fd field_descriptor
)
{
    using VT = Fd::ValueType;
    // Look the field up by name — a missing key is fine, this codec is lenient about absent
    // JSON keys by design, so it counts as SUCCESS, not an error.
    simdjson::ondemand::value field_value;
    auto ec = json_object.find_field_unordered(Fd::name.string_view()).get(field_value);
    if (ec == simdjson::NO_SUCH_FIELD) {
        return simdjson::SUCCESS;
    }
    if (ec) {
        return ec;
    }
    // Present — decode through the field's own FieldConverter, then write it via the setter.
    VT value{};
    if (auto inner_error_code = FieldConverter<VT>::from_simdjson(field_value, value);
        inner_error_code) {
        return inner_error_code;
    }
    serde::FieldAccess<Fd>{}.set(out, std::move(value));
    return simdjson::SUCCESS;
}

/**
 * @brief TOML counterpart of `extract_simdjson_field`: extracts one field onto `out`.
 * @tparam Fd the FieldDesc naming which field to extract.
 * @param table the TOML table to look the field up in.
 * @param out the object to mutate with the extracted field.
 * @note Whether a missing field is an error is decided by `FieldConverter<VT>::from_toml`.
 * @return success, or an error if the value fails to extract or convert.
 */
template<typename Fd>
std::expected<void, std::string>
extract_toml_field(const toml::table& table, typename Fd::ClassType& out, Fd field_descriptor)
{
    using VT = Fd::ValueType;
    // Missing-vs-error leniency is entirely up to VT's own FieldConverter::from_toml — this
    // function just propagates whatever it decides.
    auto result = FieldConverter<VT>::from_toml(table, Fd::name.string_view());
    if (!result) {
        return std::unexpected{result.error()};
    }
    serde::FieldAccess<Fd>{}.set(out, std::move(*result));
    return {};
}

/**
 * @brief Builds the `rfl::NamedTuple` view of `object`, as a constrained entry point.
 * @tparam T the serializable type being converted.
 * @param object the instance to convert.
 * @return the NamedTuple built from `object`'s reflected fields.
 */
template<ISerializable T>
auto rfl_build_from(const T& object)
{
    return NamedTupleBridge::build(object, Serializable<T>::fields());
}

} // namespace serde

export namespace serde {

/**
 * @brief Fills `object` from `table`, stopping at the first field failure.
 * @tparam T the serializable type being populated.
 * @param table the parsed TOML table to read fields from.
 * @param object the object to populate in place.
 * @note Short-circuits: the first error latches and later fields are never attempted.
 * @return success, or the first field-extraction error.
 */
template<ISerializable T>
std::expected<void, std::string> TomlParser::from_toml_impl(const toml::table& table, T& object)
{
    std::expected<void, std::string> result{};
    // Fold over every field in order — `result && (...)` means the moment one extraction
    // fails, `result` latches onto that first error and every remaining field is skipped
    // entirely rather than attempted.
    std::apply(
        [&](auto... fields)
        {
            ((result ? (result = extract_toml_field(table, object, fields)) : result), ...);
        },
        Serializable<T>::fields()
    );
    return result;
}

} // namespace serde

// ─── rfl::Reflector + simdjson::tag_invoke ────────────────────────────────────
// Exported so :json can use them when instantiating to_json/from_json.

export namespace rfl {

/**
 * @brief rfl's reflection hook for every `ISerializable` type.
 * @note Lets rfl's writers handle FieldDesc types without anything rfl-specific in them.
 * @tparam T the serializable type being reflected.
 */
template<serde::ISerializable T>
class Reflector<T>
{
public:
    using ReflType = decltype(serde::rfl_build_from(std::declval<const T&>()));

    /**
     * @brief Reconstructs a `T` from its NamedTuple form.
     * @note Default-constructs `T` first, so `T` must be default constructible.
     * @param named_tuple the NamedTuple to read field values from.
     * @return the reconstructed `T`.
     */
    static T to(const ReflType& named_tuple) noexcept
    {
        // Default-construct T, then let apply_named_tuple_to fill in every reflected field.
        T object;
        serde::NamedTupleBridge::apply(object, named_tuple, serde::Serializable<T>::fields());
        return object;
    }

    /**
     * @brief Builds the NamedTuple representation of a `T`.
     * @param object the instance to convert.
     * @return the NamedTuple built from `object`'s reflected fields.
     */
    static ReflType from(const T& object)
    {
        return serde::rfl_build_from(object);
    }
};

namespace internal {

    /**
     * @brief Opts serde models out of rfl's raw aggregate binding; `Reflector<T>` handles them.
     * @return always false; decoding always goes through `Reflector<T>`.
     */
    template<serde::ISerializable T>
    constexpr bool has_fields()
    {
        return false;
    }

} // namespace internal

} // namespace rfl

export namespace simdjson {

/**
 * @brief Deserializes any `ISerializable` `T` out of a JSON object.
 * @tparam V the simdjson value-like type being read from.
 * @tparam T the serializable type being deserialized into.
 * @param json_value the simdjson value to read; must hold a JSON object.
 * @param object the object to populate in place.
 * @note Extracts in field order and skips the rest after the first failure.
 * @return a simdjson error code, SUCCESS when every field decoded.
 */
template<typename V, serde::ISerializable T>
error_code tag_invoke(deserialize_tag tag, V& json_value, T& object)
{
    // Must actually be a JSON object before any field extraction can start.
    ondemand::object json_object;
    if (auto ec = json_value.get_object().get(json_object); ec) {
        return ec;
    }

    // Fold across every reflected field, in Serializable<T>::fields() order — once `result`
    // stops being SUCCESS, remaining fields are skipped entirely rather than attempted.
    error_code result = SUCCESS;
    std::apply(
        [&](auto... fields)
        {
            ((result == SUCCESS
                  ? (result = serde::extract_simdjson_field(json_object, object, fields))
                  : SUCCESS),
             ...);
        },
        serde::Serializable<T>::fields()
    );
    return result;
}

} // namespace simdjson
