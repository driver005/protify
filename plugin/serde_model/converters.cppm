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
 * @brief Extracts one field (described by `Fd`) from a simdjson object and writes it onto
 * `out` via the field's setter — the per-field unit that `tag_invoke` fans out over for
 * every field in `Serializable<T>::fields()`.
 * @tparam Fd the FieldDesc describing which field to extract.
 * @param json_object the simdjson object to look the field up in.
 * @param out the object to write the extracted field onto, mutated in place.
 * @note A missing field (`NO_SUCH_FIELD`) is treated as SUCCESS, not an error — this codec
 * is lenient about absent JSON keys by design, whatever default the setter's target already
 * holds just stays put.
 * @return a simdjson error_code — SUCCESS if the field was absent or decoded clean.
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
    serde::FieldAccess::set<Fd>(out, std::move(value));
    return simdjson::SUCCESS;
}

/**
 * @brief The TOML-side counterpart to extract_simdjson_field — extracts one field
 * (described by `Fd`) from a TOML table and writes it onto `out` via the field's setter.
 * @tparam Fd the FieldDesc describing which field to extract.
 * @param table the TOML table to look the field up in.
 * @param out the object to write the extracted field onto, mutated in place.
 * @note Unlike the simdjson twin, a missing field here is NOT automatically SUCCESS — that
 * call is deferred entirely to `FieldConverter<VT>::from_toml`, whose missing-field
 * behavior varies per specialization (some error, some default to empty/nullopt). Check the
 * specific FieldConverter before assuming leniency.
 * @return success, or an error message if the field's value fails to extract or convert.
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
    serde::FieldAccess::set<Fd>(out, std::move(*result));
    return {};
}

/**
 * @brief Builds the rfl::NamedTuple representation of `object` — a thin named wrapper over
 * build_named_tuple, kept separate so rfl::Reflector<T>::from can call it with a clean,
 * concept-constrained entry point.
 * @tparam T the serializable type being converted; constrained to `ISerializable`.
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
 * @brief Out-of-line definition of TomlParser::from_toml_impl (forward-declared at the top
 * of this file) — walks every reflected field of `T` and short-circuits on the first
 * extraction failure, bet.
 * @tparam T the serializable type being populated.
 * @param table the already-parsed TOML table to read fields from.
 * @param object the object to populate, mutated in place.
 * @note The `result && (result = extract_toml_field(...))` fold stops calling
 * `extract_toml_field` for remaining fields the instant one fails — `result` stays at that
 * first error, later fields (even ones that would've succeeded) are simply never attempted.
 * @return success, or the first field-extraction error encountered.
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
 * @brief rfl's own Reflector customization point, specialized for every ISerializable T —
 * this is what lets rfl's generic machinery (rfl::json::write, rfl::toml::write, etc.) work
 * on this codebase's FieldDesc-based types without them ever inheriting from or wrapping
 * anything rfl-specific.
 * @tparam T the serializable type being reflected; constrained to `serde::ISerializable`.
 */
template<serde::ISerializable T>
class Reflector<T>
{
public:
    using ReflType = decltype(serde::rfl_build_from(std::declval<const T&>()));

    /**
     * @brief Reconstructs a T from its NamedTuple representation — called by rfl whenever
     * it needs to materialize a T out of reflected data (e.g. deserializing).
     * @param named_tuple the NamedTuple to read field values from.
     * @return the reconstructed T.
     */
    static T to(const ReflType& named_tuple) noexcept
    {
        // Default-construct T, then let apply_named_tuple_to fill in every reflected field.
        T object;
        serde::NamedTupleBridge::apply(object, named_tuple, serde::Serializable<T>::fields());
        return object;
    }

    /**
     * @brief Builds the NamedTuple representation of a T — called by rfl whenever it needs
     * to walk a T's fields (e.g. serializing).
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
     * @brief serde-owned models must be decoded through Reflector<T>, never by rfl's raw
     *        aggregate binding. A derived model with data-carrying bases cannot be aggregate-bound.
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
 * @brief Definition of the ADL customization point forward-declared at the top of this
 * file — the actual entry point simdjson calls (directly, or via FieldConverter<VT
 * ISerializable>::from_simdjson recursing into a nested type) to deserialize any
 * ISerializable T out of a JSON object.
 * @tparam V the simdjson value-like type being deserialized from.
 * @tparam T the serializable type being deserialized into; constrained to
 * `serde::ISerializable`.
 * @param json_value the simdjson value to read — must hold a JSON object.
 * @param object the object to populate, mutated in place.
 * @note Fields are extracted in `Serializable<T>::fields()` order, and the fold
 * short-circuits on the first failure — once `result != SUCCESS`, every remaining field is
 * skipped entirely rather than attempted, no cap.
 * @return a simdjson error_code — SUCCESS if every field decoded clean.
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
