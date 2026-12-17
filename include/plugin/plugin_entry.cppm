export module plugin_register:plugin_entry;

import std;

export namespace plugin {

/**
 * @brief One loaded plugin in the process-wide register.
 * @note `instance` is the type-erased object; handles hide behind capability bits.
 */
struct PluginEntry
{
    std::string name{};
    std::string version{};
    std::uint32_t capabilities{0};
    void* instance{nullptr};
    std::unordered_map<std::uint32_t, void*> interfaces{};
};

} // namespace plugin
