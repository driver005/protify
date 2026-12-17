export module plugin_runtime:plugin_info;

import std;

export namespace plugin {

class PluginInfo
{
public:
    std::string stem{};
    std::string path{};
    std::string name{};
    std::string version{};
    std::uint32_t capabilities{0};
};

} // namespace plugin
