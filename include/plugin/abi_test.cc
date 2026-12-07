#include <congelado/cpp_plugin.hpp>

#include <cassert>
#include <cstdio>

import std;
import plugin_host_services;

namespace {

class EchoPlugin final : public plugin::CppPlugin
{
public:
    static std::string_view plugin_name()
    {
        return "echo";
    }

    static std::string_view plugin_version()
    {
        return "1.0";
    }

    static std::uint32_t plugin_capabilities()
    {
        return 1;
    }

    std::string_view name() const override
    {
        return plugin_name();
    }

    std::string_view version() const override
    {
        return plugin_version();
    }

    std::int32_t call(
        std::uint32_t operation,
        const CongeladoValue*,
        std::size_t,
        CongeladoValue* out
    ) override
    {
        if (operation == 7) {
            out->tag = CONGELADO_VALUE_I64;
            out->i64 = 42;
            return 0;
        }
        return -1;
    }
};

} // namespace

int main()
{
    using namespace plugin;

    const auto* vtable = CppPluginVTable<EchoPlugin>::entry();
    assert(vtable != nullptr);
    assert(vtable->abi_version == CONGELADO_PLUGIN_ABI_VERSION);
    assert(vtable->struct_size == sizeof(CongeladoPluginVTable));

    HostServices host;
    host.bind(
        1,
        [](std::uint32_t service, std::uint32_t operation, const CongeladoValue*, std::size_t, CongeladoValue* out)
        {
            out->tag = CONGELADO_VALUE_I64;
            out->i64 = service * 100 + operation;
            return 0;
        }
    );
    const auto* host_table = host.vtable();
    CongeladoValue output{};
    assert(host_table->service_call(host_table->ctx, 1, 3, nullptr, 0, &output) == 0);
    assert(output.tag == CONGELADO_VALUE_I64);
    assert(output.i64 == 103);

    void* instance = vtable->create(host_table, nullptr);
    assert(instance != nullptr);
    CongeladoValue result{};
    assert(vtable->call(instance, 7, nullptr, 0, &result) == 0);
    assert(result.tag == CONGELADO_VALUE_I64);
    assert(result.i64 == 42);
    vtable->destroy(instance);

    const auto entry = [](std::uint32_t version) { return CppPluginVTable<EchoPlugin>::entry(); };
    assert(entry(CONGELADO_PLUGIN_ABI_VERSION) == vtable);

    std::puts("plugin ABI tests passed");
    return 0;
}
