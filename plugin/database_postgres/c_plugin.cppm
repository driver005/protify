module;

#include <congelado/cpp_plugin.hpp>
#include <dlfcn.h>

export module database_postgres_plugin;

import std;
import interfaces;
import shared;

namespace {

struct PGconn;
struct PGresult;

using PQconnectdbFn = PGconn* (*)(const char*);
using PQstatusFn = int (*)(const PGconn*);
using PQerrorMessageFn = char* (*)(const PGconn*);
using PQfinishFn = void (*)(PGconn*);
using PQexecFn = PGresult* (*)(PGconn*, const char*);
using PQresultStatusFn = int (*)(const PGresult*);
using PQntuplesFn = int (*)(const PGresult*);
using PQnfieldsFn = int (*)(const PGresult*);
using PQfnameFn = char* (*)(const PGresult*, int);
using PQgetvalueFn = char* (*)(const PGresult*, int, int);
using PQgetisnullFn = int (*)(const PGresult*, int, int);
using PQclearFn = void (*)(PGresult*);

class LibPq
{
public:
    bool load() noexcept
    {
        for (const char* name: {"libpq.so.5", "libpq.so"}) {
            m_library = dlopen(name, RTLD_NOW | RTLD_LOCAL);
            if (m_library != nullptr) {
                break;
            }
        }

        if (m_library == nullptr) {
            return false;
        }

        return load_symbol(connectdb, "PQconnectdb") && load_symbol(status, "PQstatus") &&
               load_symbol(error_message, "PQerrorMessage") && load_symbol(finish, "PQfinish") &&
               load_symbol(exec, "PQexec") && load_symbol(result_status, "PQresultStatus") &&
               load_symbol(ntuples, "PQntuples") && load_symbol(nfields, "PQnfields") &&
               load_symbol(fname, "PQfname") && load_symbol(getvalue, "PQgetvalue") &&
               load_symbol(getisnull, "PQgetisnull") && load_symbol(clear, "PQclear");
    }

    ~LibPq()
    {
        if (m_library != nullptr) {
            dlclose(m_library);
        }
    }

    LibPq(const LibPq&) = delete;
    LibPq& operator=(const LibPq&) = delete;

    LibPq() = default;

    PQconnectdbFn connectdb{nullptr};
    PQstatusFn status{nullptr};
    PQerrorMessageFn error_message{nullptr};
    PQfinishFn finish{nullptr};
    PQexecFn exec{nullptr};
    PQresultStatusFn result_status{nullptr};
    PQntuplesFn ntuples{nullptr};
    PQnfieldsFn nfields{nullptr};
    PQfnameFn fname{nullptr};
    PQgetvalueFn getvalue{nullptr};
    PQgetisnullFn getisnull{nullptr};
    PQclearFn clear{nullptr};

private:
    template<typename T>
    bool load_symbol(T& target, const char* name) noexcept
    {
        void* symbol = dlsym(m_library, name);
        if (symbol == nullptr) {
            return false;
        }
        target = reinterpret_cast<T>(symbol);
        return true;
    }

    void* m_library{nullptr};
};

void append_json_string(std::string& out, std::string_view value)
{
    out += '"';

    for (const char character: value) {
        switch (character) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\b':
                out += "\\b";
                break;
            case '\f':
                out += "\\f";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                out += character;
                break;
        }
    }

    out += '"';
}

class PostgresDatabase final : public plugin::CppPlugin, public interfaces::IDatabase
{
public:
    static std::string_view plugin_name()
    {
        return "database_postgres";
    }

    static std::string_view plugin_version()
    {
        return "1.0.0";
    }

    static std::uint32_t plugin_capabilities()
    {
        return CONGELADO_CAP_STORAGE;
    }

    std::string_view name() const override
    {
        return plugin_name();
    }

    std::string_view version() const override
    {
        return plugin_version();
    }

    std::uint32_t capabilities() const noexcept override
    {
        return plugin_capabilities();
    }

    void configure(const CongeladoConfig* config) override
    {
        if (config == nullptr) {
            return;
        }

        std::string host{"localhost"};
        std::string port{"5432"};
        std::string dbname{"protify"};
        std::string user{"postgres"};
        std::string password;

        for (std::size_t i = 0; i + 1 < config->count; i += 2) {
            const std::string KEY{config->entries[i].data, config->entries[i].size};
            const std::string VALUE{config->entries[i + 1].data, config->entries[i + 1].size};

            if (KEY == "connection") {
                m_conninfo = VALUE;
            } else if (KEY == "host") {
                host = VALUE;
            } else if (KEY == "port") {
                port = VALUE;
            } else if (KEY == "dbname") {
                dbname = VALUE;
            } else if (KEY == "user") {
                user = VALUE;
            } else if (KEY == "password") {
                password = VALUE;
            }
        }

        if (m_conninfo.empty()) {
            m_conninfo = std::format(
                "host='{}' port='{}' dbname='{}' user='{}' password='{}'",
                host,
                port,
                dbname,
                user,
                password
            );
        }
    }

    std::int32_t on_ready() override
    {
        if (m_conninfo.empty()) {
            return 0;
        }

        if (!m_pq.load()) {
            return 0;
        }

        m_conn = m_pq.connectdb(m_conninfo.c_str());
        if (m_conn == nullptr || m_pq.status(m_conn) != 0) {
            if (m_conn != nullptr) {
                m_pq.finish(m_conn);
                m_conn = nullptr;
            }
        }

        return 0;
    }

    void on_shutdown() override
    {
        if (m_conn != nullptr && m_pq.finish != nullptr) {
            m_pq.finish(m_conn);
            m_conn = nullptr;
        }
    }

    [[nodiscard]] std::string_view backend_name() const noexcept override
    {
        return "postgres";
    }

    [[nodiscard]] bool is_connected() const noexcept override
    {
        return m_conn != nullptr;
    }

    void create(std::string_view payload, shared::QueryReadFn&& result) noexcept override
    {
        exec(payload, std::move(result));
    }

    void query(std::string_view payload, shared::QueryReadFn&& result) noexcept override
    {
        exec(payload, std::move(result));
    }

    void insert(std::string_view payload, shared::QueryReadFn&& result) noexcept override
    {
        exec(payload, std::move(result));
    }

    void update(std::string_view payload, shared::QueryReadFn&& result) noexcept override
    {
        exec(payload, std::move(result));
    }

    void remove(std::string_view payload, shared::QueryReadFn&& result) noexcept override
    {
        exec(payload, std::move(result));
    }

    std::int32_t call(
        std::uint32_t operation,
        const CongeladoValue* /*args*/,
        std::size_t /*arg_count*/,
        CongeladoValue* out
    ) override
    {
        if (operation != 0 || out == nullptr) {
            return -1;
        }
        out->tag = CONGELADO_VALUE_HANDLE;
        out->flags = 0;
        out->ptr = static_cast<interfaces::IDatabase*>(this);
        return 0;
    }

private:
    void exec(std::string_view sql, shared::QueryReadFn&& result) noexcept
    {
        if (!result) {
            return;
        }

        if (m_conn == nullptr || m_pq.exec == nullptr) {
            result("");
            return;
        }

        const std::string TEXT{sql};
        PGresult* query_result = m_pq.exec(m_conn, TEXT.c_str());
        if (query_result == nullptr) {
            result("");
            return;
        }

        const int STATUS = m_pq.result_status(query_result);

        if (STATUS == 2) { // PGRES_TUPLES_OK
            result(rows_to_json(query_result));
        } else if (STATUS == 1) { // PGRES_COMMAND_OK
            result("ok");
        } else {
            result("");
        }

        m_pq.clear(query_result);
    }

    [[nodiscard]] std::string rows_to_json(const PGresult* result) const
    {
        const int ROWS = m_pq.ntuples(result);
        const int COLUMNS = m_pq.nfields(result);

        std::string json = "[";

        for (int row = 0; row < ROWS; ++row) {
            if (row > 0) {
                json += ',';
            }

            json += '{';

            for (int column = 0; column < COLUMNS; ++column) {
                if (column > 0) {
                    json += ',';
                }

                append_json_string(json, m_pq.fname(result, column));
                json += ':';

                if (m_pq.getisnull(result, row, column) != 0) {
                    json += "null";
                } else {
                    append_json_string(json, m_pq.getvalue(result, row, column));
                }
            }

            json += '}';
        }

        json += ']';
        return json;
    }

    LibPq m_pq{};
    PGconn* m_conn{nullptr};
    std::string m_conninfo{};
};

} // namespace

CONGELADO_CPP_PLUGIN(PostgresDatabase)
