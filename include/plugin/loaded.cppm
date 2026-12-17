export module plugin_runtime:loaded;

import std;
import plugin_loader;

export namespace plugin {

class Loaded
{
public:
    PluginLoader loader;
    void* instance{nullptr};
};

} // namespace plugin
