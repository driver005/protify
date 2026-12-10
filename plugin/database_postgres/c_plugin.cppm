module;

#include <congelado/cpp_plugin.hpp>
#include <libpq-fe.h>

export module database_postgres_plugin;

import std;
import interfaces;
import shared;

namespace {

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
        return CONGELADO_CAP_DATABASE;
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

        m_conn = PQconnectdb(m_conninfo.c_str());
        if (m_conn == nullptr || PQstatus(m_conn) != CONNECTION_OK) {
            if (m_conn != nullptr) {
                PQfinish(m_conn);
                m_conn = nullptr;
            }
            return -1;
        }

        return 0;
    }

    void on_shutdown() override
    {
        if (m_conn != nullptr) {
            PQfinish(m_conn);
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

        if (m_conn == nullptr) {
            result("");
            return;
        }

        const std::string TEXT{sql};
        PGresult* query_result = PQexec(m_conn, TEXT.c_str());
        if (query_result == nullptr) {
            result("");
            return;
        }

        const int STATUS = PQresultStatus(query_result);

        if (STATUS == 2) { // PGRES_TUPLES_OK
            result(rows_to_json(query_result));
        } else if (STATUS == 1) { // PGRES_COMMAND_OK
            result("ok");
        } else {
            result("");
        }

        PQclear(query_result);
    }

    [[nodiscard]] std::string rows_to_json(const PGresult* result) const
    {
        const int ROWS = PQntuples(result);
        const int COLUMNS = PQnfields(result);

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

                append_json_string(json, PQfname(result, column));
                json += ':';

                if (PQgetisnull(result, row, column) != 0) {
                    json += "null";
                } else {
                    append_json_string(json, PQgetvalue(result, row, column));
                }
            }

            json += '}';
        }

        json += ']';
        return json;
    }

    PGconn* m_conn{nullptr};
    std::string m_conninfo{};
};

} // namespace

CONGELADO_CPP_PLUGIN(PostgresDatabase)
