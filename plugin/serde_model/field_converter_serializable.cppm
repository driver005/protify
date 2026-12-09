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
 * @brief Converter for nested `ISerializable` types, recursing object in object.
 * @note `rfl_type` is the full NamedTuple shape, not a primitive.
 * @tparam VT the nested serializable type; constrained to `ISerializable`.
 */
template<typename VT>
    requires ISerializable<VT>
class FieldConverter<VT>
{
public:
    using rfl_type =
        decltype(NamedTupleBridge::build(std::declval<const VT&>(), Serializable<VT>::fields()));

    /**
     * @brief Reads a nested object by delegating to `VT`'s own `tag_invoke`.
     * @param json_value the simdjson value to read; must hold a JSON object.
     * @param out the destination for the decoded nested object.
     * @return a simdjson error code, SUCCESS on a clean decode.
     */
    static simdjson::error_code from_simdjson(simdjson::ondemand::value& json_value, VT& out)
    {
        return simdjson::tag_invoke(simdjson::deserialize_tag{}, json_value, out);
    }

    /**
     * @brief Reads a nested object from a TOML sub-table.
     * @param table the TOML table to read from.
     * @param field_name the key to look up.
     * @return the decoded object, or an error if the field is not a table or a field fails.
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

    /**
     * @brief Converts a nested object to its full NamedTuple representation.
     * @param value the nested object to convert.
     * @return the NamedTuple built from `value`'s fields.
     */
    static rfl_type to_rfl(const VT& value)
    {
        return NamedTupleBridge::build(value, Serializable<VT>::fields());
    }

    /**
     * @brief Converts a NamedTuple back into a nested object.
     * @param named_tuple the NamedTuple to read field values from.
     * @return the reconstructed nested object.
     */
    static VT from_rfl(const rfl_type& named_tuple)
    {
        // Build a fresh default VT, then populate it field-by-field from the tuple.
        VT result;
        NamedTupleBridge::apply(result, named_tuple, Serializable<VT>::fields());
        return result;
    }
};

/**
 * @brief Converter for an optional nested object; layers null handling on top.
 * @tparam VT the nested serializable type; constrained to `ISerializable`.
 */
template<typename VT>
    requires ISerializable<VT>
class FieldConverter<std::optional<VT>>
{
public:
    using InnerRfl = FieldConverter<VT>::rfl_type;
    using rfl_type = std::optional<InnerRfl>;

    /**
     * @brief Reads an optional nested object; JSON `null` becomes `nullopt`.
     * @param json_value the simdjson value to read from.
     * @param out the destination for the decoded value.
     * @return a simdjson error code, SUCCESS whether `out` ends up set or empty.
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
     * @brief Reads an optional nested object from TOML.
     * @param table the TOML table to read from.
     * @param field_name the key to look up.
     * @note A missing sub-table is `nullopt`; a present but broken one still errors.
     * @return the decoded value, or `nullopt` when the field is absent.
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

    /**
     * @brief Converts an optional nested object to its optional NamedTuple form.
     * @param value the optional nested object to convert.
     * @return `nullopt` if `value` is empty, else its NamedTuple representation.
     */
    static rfl_type to_rfl(const std::optional<VT>& value)
    {
        // Empty stays empty, otherwise delegate to the plain-VT converter.
        if (!value) {
            return std::nullopt;
        }
        return FieldConverter<VT>::to_rfl(*value);
    }

    /**
     * @brief Converts an optional NamedTuple back into an optional nested object.
     * @param named_tuple the optional NamedTuple to read field values from.
     * @return `nullopt` if empty, else the reconstructed nested object.
     */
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
 * @brief Converter for a vector of nested objects, decoding element by element.
 * @tparam VT the nested element type; constrained to `ISerializable`.
 */
template<typename VT>
    requires ISerializable<VT>
class FieldConverter<std::vector<VT>>
{
public:
    using InnerRfl = FieldConverter<VT>::rfl_type;
    using rfl_type = std::vector<InnerRfl>;

    /**
     * @brief Reads a vector field, decoding every array element as a nested object.
     * @param json_value the simdjson value to read; must hold a JSON array.
     * @param out the destination vector, appended to and not cleared first.
     * @return a simdjson error code, propagating the first element-level error.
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
     * @brief Reads a vector field from a TOML array of tables.
     * @param table the TOML table to read from.
     * @param field_name the key to look up.
     * @note A missing array yields an empty vector; a non-table element is an error.
     * @return the elements in order, or the first element error encountered.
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

    /**
     * @brief Converts a vector of nested objects to a vector of NamedTuple forms.
     * @param value the vector of nested objects to convert.
     * @return one NamedTuple per element, in the same order.
     */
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

    /**
     * @brief Converts a vector of NamedTuples back into nested objects.
     * @param named_tuple the vector of NamedTuples to convert.
     * @return one reconstructed object per element, in the same order.
     */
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
