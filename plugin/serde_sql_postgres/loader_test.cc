#include <cassert>
#include <congelado/c_plugin.h>
#include <cstdio>
#include <rfl/to_generic.hpp>

import std;
import plugin_loader;
import interfaces;
import serde;

int main()
{
    const char* srcdir = std::getenv("TEST_SRCDIR");
    const char* workspace = std::getenv("TEST_WORKSPACE");
    assert(srcdir != nullptr);

    const std::filesystem::path PATH = std::filesystem::path{srcdir} /
                                       (workspace != nullptr ? workspace : "_main") /
                                       "plugin/serde_sql_postgres/libserde_sql_postgres_plugin.so";

    plugin::PluginLoader loader{PATH.string()};
    assert(loader.loaded());

    const CongeladoPluginVTable* vtable = loader.vtable();
    assert(vtable != nullptr);
    assert(vtable->abi_version == CONGELADO_PLUGIN_ABI_VERSION);

    const CongeladoStr NAME = vtable->name();
    assert(std::string_view{NAME.data, NAME.size} == "serde_sql_postgres");
    assert(vtable->capabilities() == CONGELADO_CAP_SERDE);

    void* instance = vtable->create(nullptr, nullptr);
    assert(instance != nullptr);

    CongeladoValue out{};
    assert(vtable->call(instance, 0, nullptr, 0, &out) == 0);
    assert(out.tag == CONGELADO_VALUE_HANDLE);

    auto* format = static_cast<interfaces::ISerdeFormat*>(out.ptr);
    assert(format->content_type() == "application/sql");
    assert(format->type_mapping().size() == 11);

    serde::SqlRequest request{};
    request.op = "create_table";
    request.table_name = "records";
    request.columns.push_back(
        serde::SqlColumnDesc{
            .name = "id",
            .kind = 4,
            .primary_key = true,
            .nullable = false,
        }
    );

    auto sql = format->encode(rfl::to_generic(request));
    assert(sql.has_value());
    assert(sql->contains("CREATE TABLE IF NOT EXISTS records"));
    assert(sql->contains("id INTEGER PRIMARY KEY"));

    vtable->destroy(instance);

    std::puts("sql_postgres plugin dlopen test passed");
    return 0;
}
