module;

#define UUID_SYSTEM_GENERATOR
#include <rfl.hpp>
#include <rfl/enums.hpp>
#include <simdjson.h>
#include <toml++/toml.hpp>
#include <uuid.h>

export module serde_model:field_converter_serializable;

import std;
import serde_core;
import :field_converter;
import :named_tuple;

export namespace serde {

// ─── ISerializable FieldConverter specializations ────────────────────────────

/**
 * @brief FieldConverter specialization for nested ISerializable types — recursion point for
 * object-in-object fields. `rfl_type` here isn't a primitive, it's the whole NamedTuple
 * shape `build_named_tuple` produces for `VT`, since a nested object still needs to be
 * reflected all the way down for rfl's own machinery to handle it.
 * @tparam VT the nested serializable type being converted; constrained to `ISerializable`.
 */
template<typename VT>
    requires ISerializable<VT>
class FieldConverter<VT>
{
public:
    using rfl_type =
        decltype(NamedTupleBridge::build(std::declval<const VT&>(), Serializable<VT>::fields()));

    /**
     * @brief Reads a nested-object field by delegating straight to `VT`'s own
     * `simdjson::tag_invoke` overload — this is the recursive step, one object deep per
     * call.
     * @param json_value the simdjson value to read from — must hold a JSON object.
     * @param out the destination to write the decoded nested object into.
     * @return a simdjson error_code — SUCCESS on a clean decode.
     */
    static simdjson::error_code from_simdjson(simdjson::ondemand::value& json_value, VT& out)
    {
        return simdjson::tag_invoke(simdjson::deserialize_tag{}, json_value, out);
    }

    /**
     * @brief Reads a nested-object field from a TOML sub-table, delegating to
     * TomlParser::from_toml_impl — the TOML-side recursive step.
     * @param table the TOML table to read from.
     * @param field_name the key to look up.
     * @return the decoded nested object, or an error message if the field isn't a TOML
     * table or any of its own fields fail to extract.
     */
    static std::expected<VT, std::string>
    from_toml(const toml::table& table, std::string_view field_name)
    {
        // Nested object needs a nested TOML table — anything else is an immediate type error.
        const auto* sub_table =
            table[field_name].as_table(); // FIXME(clang-tidy): unchecked operator[], consider .at()
        if (sub_table == nullptr) {
            return std::unexpected{std::format("field '{}' must be a TOML table", field_name)};
        }
        // Recurse one level deeper into VT's own fields.
        VT result;
        if (auto outcome = TomlParser::from_toml_impl(*sub_table, result); !outcome) {
            return std::unexpected{outcome.error()};
        }
        return result;
    }

    /// @brief Converts a nested object to its full NamedTuple rfl representation.
    /// @param value the nested object to convert.
    /// @return the NamedTuple built from `value`'s reflected fields.
    static rfl_type to_rfl(const VT& value)
    {
        return NamedTupleBridge::build(value, Serializable<VT>::fields());
    }

    /// @brief Converts an rfl-facing NamedTuple back into a nested object.
    /// @param named_tuple the NamedTuple to read field values from.
    /// @return the reconstructed nested object.
    static VT from_rfl(const rfl_type& named_tuple)
    {
        // Build a fresh default VT, then populate it field-by-field from the tuple.
        VT result;
        NamedTupleBridge::apply(result, named_tuple, Serializable<VT>::fields());
        return result;
    }
};

/**
 * @brief FieldConverter specialization for an optional nested ISerializable object — layers
 * null-handling on top of the plain-VT specialization above, delegating the actual
 * object-decoding work to it.
 * @tparam VT the nested serializable type being converted; constrained to `ISerializable`.
 */
template<typename VT>
    requires ISerializable<VT>
class FieldConverter<std::optional<VT>>
{
public:
    using InnerRfl = FieldConverter<VT>::rfl_type;
    using rfl_type = std::optional<InnerRfl>;

    /**
     * @brief Reads an optional nested-object field — a JSON `null` maps to `nullopt`,
     * anything else delegates to `FieldConverter<VT>::from_simdjson`.
     * @param json_value the simdjson value to read from.
     * @param out the destination to write the decoded value into.
     * @return a simdjson error_code — SUCCESS whether `out` ends up set or `nullopt`.
     */
    static simdjson::error_code
    from_simdjson(simdjson::ondemand::value& json_value, std::optional<VT>& out)
    {
        // Null skips the whole nested-object decode entirely.
        if (json_value.is_null()) {
            out = std::nullopt;
            return simdjson::SUCCESS;
        }
        // Otherwise delegate to the plain-VT specialization for the actual field walk.
        VT result;
        if (auto ec = FieldConverter<VT>::from_simdjson(json_value, result); ec) {
            return ec;
        }
        out = std::move(result);
        return simdjson::SUCCESS;
    }

    /**
     * @brief Reads an optional nested-object field from TOML.
     * @param table the TOML table to read from.
     * @param field_name the key to look up.
     * @note A missing sub-table maps to `nullopt`, no error — but a present sub-table that
     * fails its own field extraction still propagates that error, same asymmetry pattern as
     * the other optional-of-X specializations in this file.
     * @return the decoded optional nested object; `nullopt` if the field's absent.
     */
    static std::expected<std::optional<VT>, std::string>
    from_toml(const toml::table& table, std::string_view field_name)
    {
        // No sub-table means no value at all — nullopt, not an error.
        const auto* sub_table =
            table[field_name].as_table(); // FIXME(clang-tidy): unchecked operator[], consider .at()
        if (sub_table == nullptr) {
            return std::nullopt;
        }
        // Present sub-table still has to decode clean, same asymmetry pattern as the other
        // optional-of-X specializations in this file.
        VT result;
        if (auto outcome = TomlParser::from_toml_impl(*sub_table, result); !outcome) {
            return std::unexpected{outcome.error()};
        }
        return result;
    }

    /// @brief Converts an optional nested object to its optional-NamedTuple rfl form.
    /// @param value the optional nested object to convert.
    /// @return `nullopt` if `value` is empty, else its NamedTuple representation.
    static rfl_type to_rfl(const std::optional<VT>& value)
    {
        // Empty stays empty, otherwise delegate to the plain-VT converter.
        if (!value) {
            return std::nullopt;
        }
        return FieldConverter<VT>::to_rfl(*value);
    }

    /// @brief Converts an rfl-facing optional NamedTuple back into an optional nested
    /// object.
    /// @param named_tuple the optional NamedTuple to read field values from.
    /// @return `nullopt` if `named_tuple` is empty, else the reconstructed nested object.
    static std::optional<VT> from_rfl(const rfl_type& named_tuple)
    {
        // Same empty-stays-empty motion in reverse.
        if (!named_tuple) {
            return std::nullopt;
        }
        return FieldConverter<VT>::from_rfl(*named_tuple);
    }
};

/**
 * @brief FieldConverter specialization for a vector of nested ISerializable objects —
 * decodes/encodes element by element, delegating each one to the plain-VT specialization.
 * @tparam VT the nested serializable element type; constrained to `ISerializable`.
 */
template<typename VT>
    requires ISerializable<VT>
class FieldConverter<std::vector<VT>>
{
public:
    using InnerRfl = FieldConverter<VT>::rfl_type;
    using rfl_type = std::vector<InnerRfl>;

    /**
     * @brief Reads a vector-of-nested-objects field, decoding each array element via
     * `FieldConverter<VT>::from_simdjson`.
     * @param json_value the simdjson value to read from — must hold a JSON array.
     * @param out the destination vector, appended to via `push_back` (not cleared first).
     * @return a simdjson error_code — SUCCESS on a clean decode, propagates the first
     * element-level error otherwise.
     */
    static simdjson::error_code
    from_simdjson(simdjson::ondemand::value& json_value, std::vector<VT>& out)
    {
        // Must be a JSON array first.
        simdjson::ondemand::array json_array;
        if (auto ec = json_value.get_array().get(json_array); ec) {
            return ec;
        }
        // Decode each element as a full nested VT, one recursive call per element.
        for (auto element: json_array) {
            simdjson::ondemand::value element_value;
            if (auto ec = element.get(element_value); ec) {
                return ec;
            }
            VT result;
            if (auto ec = FieldConverter<VT>::from_simdjson(element_value, result); ec) {
                return ec;
            }
            out.push_back(std::move(result));
        }
        return simdjson::SUCCESS;
    }

    /**
     * @brief Reads a vector-of-nested-objects field from a TOML array of tables.
     * @param table the TOML table to read from.
     * @param field_name the key to look up.
     * @note A missing array resolves to an empty vector, no error — but every present
     * element must be a TOML table, no exceptions, that part does error hard.
     * @return the decoded elements in order, or an error message the moment any element
     * isn't a TOML table or fails its own field extraction.
     */
    static std::expected<std::vector<VT>, std::string>
    from_toml(const toml::table& table, std::string_view field_name)
    {
        // Missing array resolves to empty, no error.
        const auto* toml_array =
            table[field_name].as_array(); // FIXME(clang-tidy): unchecked operator[], consider .at()
        if (toml_array == nullptr) {
            return std::vector<VT>{};
        }
        std::vector<VT> result;
        result.reserve(toml_array->size());
        // Every present element must be a TOML table and must decode as a full VT — no
        // exceptions on either front.
        for (const auto& element: *toml_array) {
            const auto* sub_table = element.as_table();
            if (sub_table == nullptr) {
                return std::unexpected{
                    std::format("element of '{}' must be a TOML table", field_name)
                };
            }
            VT value;
            if (auto outcome = TomlParser::from_toml_impl(*sub_table, value); !outcome) {
                return std::unexpected{outcome.error()};
            }
            result.push_back(std::move(value));
        }
        return result;
    }

    /// @brief Converts a vector of nested objects to a vector of their NamedTuple forms.
    /// @param value the vector of nested objects to convert.
    /// @return a vector with one NamedTuple per element, same order.
    static rfl_type to_rfl(const std::vector<VT>& value)
    {
        // Reserve up front, then convert each element via the plain-VT converter.
        rfl_type result;
        result.reserve(value.size());
        for (const auto& element: value) {
            result.push_back(FieldConverter<VT>::to_rfl(element));
        }
        return result;
    }

    /// @brief Converts an rfl-facing vector of NamedTuples back into nested objects.
    /// @param named_tuple the vector of NamedTuples to convert.
    /// @return a vector with one reconstructed object per NamedTuple, same order.
    static std::vector<VT> from_rfl(const rfl_type& named_tuple)
    {
        // Same reserve-then-convert motion, in reverse.
        std::vector<VT> result;
        result.reserve(named_tuple.size());
        for (const auto& element: named_tuple) {
            result.push_back(FieldConverter<VT>::from_rfl(element));
        }
        return result;
    }
};

} // namespace serde
