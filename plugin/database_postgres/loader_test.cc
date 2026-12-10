#include <cassert>
#include <congelado/c_plugin.h>
#include <cstdio>

import std;
import plugin_loader;
import interfaces;

int main()
{
    const char* srcdir = std::getenv("TEST_SRCDIR");
    const char* workspace = std::getenv("TEST_WORKSPACE");
    assert(srcdir != nullptr);

    const std::filesystem::path PATH = std::filesystem::path{srcdir} /
                                       (workspace != nullptr ? workspace : "_main") /
                                       "plugin/database_postgres/libdatabase_postgres_plugin.so";

    plugin::PluginLoader loader{PATH.string()};
    assert(loader.loaded());

    const CongeladoPluginVTable* vtable = loader.vtable();
    assert(vtable != nullptr);
    assert(vtable->abi_version == CONGELADO_PLUGIN_ABI_VERSION);

    const CongeladoStr NAME = vtable->name();
    assert(std::string_view{NAME.data, NAME.size} == "database_postgres");
    assert(vtable->capabilities() == CONGELADO_CAP_DATABASE);

    constexpr std::string_view CONNECTION =
        "host='127.0.0.1' port='1' dbname='nope' user='nope' connect_timeout='1'";
    CongeladoStr entries[2] = {
        {"connection", 10},
        {CONNECTION.data(), CONNECTION.size()},
    };
    CongeladoConfig config{entries, 2};

    void* failing = vtable->create(nullptr, &config);
    assert(failing != nullptr);
    assert(vtable->on_ready(failing) == -1);
    vtable->destroy(failing);

    void* instance = vtable->create(nullptr, nullptr);
    assert(instance != nullptr);

    CongeladoValue out{};
    assert(vtable->call(instance, 0, nullptr, 0, &out) == 0);
    assert(out.tag == CONGELADO_VALUE_HANDLE);

    auto* database = static_cast<interfaces::IDatabase*>(out.ptr);
    assert(database->backend_name() == "postgres");
    assert(!database->is_connected());

    bool called = false;
    database->create(
        "CREATE TABLE t (id INT)",
        [&](std::string_view result)
        {
            called = true;
            assert(result.empty());
        }
    );
    assert(called);

    vtable->destroy(instance);

    std::puts("database_postgres plugin dlopen test passed");
    return 0;
}
