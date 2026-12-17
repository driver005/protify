module;

#include <simdjson.h>

export module config:json_plugin_field_parser;

import std;
import :plugin_config;

export namespace config {

class JsonPluginFieldParser
{
public:
    /**
     * @brief Decodes one JSON plugin-section key/value pair into `plugin_config`.
     * @param plugin_config the config being built; mutated in place.
     * @param key the section key.
     * @param value the raw simdjson element to decode.
     * @note Values are tried as string, then int, then bool; `type` also gets its own field.
     */
    void parse_field(
        PluginConfig& plugin_config,
        std::string_view key,
        simdjson::dom::element value
    ) const
    {
        std::string_view view;
        std::int64_t int_value = 0;
        bool bool_value = false;

        if (value.get_string().get(view) == 0U) {
            if (key == "type") {
                plugin_config.set_type(std::string{view});
            }
            plugin_config.add_field(std::string{key}, std::string{view});
        } else if (value.get_int64().get(int_value) == 0U) {
            plugin_config.add_field(std::string{key}, std::to_string(int_value));
        } else if (value.get_bool().get(bool_value) == 0U) {
            plugin_config.add_field(std::string{key}, bool_value ? "true" : "false");
        }
    }
};

} // namespace config
