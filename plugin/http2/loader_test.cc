#include <congelado/c_plugin.h>

#include <cassert>
#include <cstdio>
#include <string_view>

import std;
import plugin_loader;

// dlopen() the real http2 .so from a host that mirrors the production host:
// the core/io modules and OpenSSL are linked into this binary and exported
// (-rdynamic), so the plugin's host-service symbols resolve at load time.
// on_ready() is not called: it needs router/contract/leverager handles from a
// live CongeladoHostVTable, which this bare loader does not provide.
int main(int argc, char** argv)
{
    const std::string path =
        argc > 1 ? argv[1] : "plugin/http2/libhttp2_protocol_plugin.so";

    plugin::PluginLoader loader{path};
    assert(loader.loaded());
    const CongeladoPluginVTable* vtable = loader.vtable();
    assert(vtable != nullptr);
    assert(vtable->abi_version == CONGELADO_PLUGIN_ABI_VERSION);

    const CongeladoStr name = vtable->name();
    assert(std::string_view{name.data, name.size} == "http2");
    const CongeladoStr version = vtable->version();
    assert(!std::string_view{version.data, version.size}.empty());
    assert(vtable->capabilities() != 0);

    void* instance = vtable->create(nullptr, nullptr);
    assert(instance != nullptr);
    vtable->destroy(instance);

    std::puts("http2 plugin dlopen test passed");
    return 0;
}
