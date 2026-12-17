export module plugin_server_runtime:server_runtime_options;

import std;

export namespace plugin {

class ServerRuntimeOptions
{
public:
    std::filesystem::path config_path{"deploy/config/congelado.toml"};
    std::filesystem::path plugin_directory{"plugins"};
    bool recursive_plugins{false};
    std::size_t threads{0};
};

} // namespace plugin
