#include <congelado/c_plugin.h>
#include <gtest/gtest.h>

import std;
import interfaces;
import mock_json_format;
import plugin_register;
import serde;

namespace {

constexpr std::array<interfaces::TypeMappingRule, 11> POSTGRES_MAPPING{{
    {0, "TEXT"},
    {1, "BOOLEAN"},
    {2, "BIGINT"},
    {3, "BIGINT"},
    {4, "INTEGER"},
    {5, "INTEGER"},
    {6, "DOUBLE PRECISION"},
    {7, "REAL"},
    {8, "BIGINT"},
    {9, "UUID"},
    {10, "JSONB"},
}};

class SqlRecord
{
public:
    void set_id(std::int32_t id)
    {
        m_id = id;
    }

    [[nodiscard]] std::int32_t get_id() const noexcept
    {
        return m_id;
    }

    void set_name(std::string name)
    {
        m_name = std::move(name);
    }

    [[nodiscard]] const std::string& get_name() const noexcept
    {
        return m_name;
    }

    static constexpr std::string_view table_name()
    {
        return "records";
    }

private:
    std::int32_t m_id{0};
    std::string m_name{};
};

} // namespace

class SqlTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        plugin::PluginRegister::instance().set_interface("mock-json", CONGELADO_CAP_SERDE, &json);
    }

    void TearDown() override
    {
        plugin::PluginRegister::instance().clear();
    }

    MockJsonFormat json{};
    serde::Store store{};
};

template<>
class serde::Serializable<SqlRecord>
{
public:
    static constexpr std::string_view table_name()
    {
        return SqlRecord::table_name();
    }

    static constexpr auto fields()
    {
        return std::tuple{
            serde::FieldDesc<
                "id",
                &SqlRecord::get_id,
                &SqlRecord::set_id,
                serde::FieldOptions{}.pk().not_null()>{},
            serde::FieldDesc<
                "name",
                &SqlRecord::get_name,
                &SqlRecord::set_name,
                serde::FieldOptions{}.not_null()>{},
        };
    }
};

TEST_F(SqlTest, MapsEveryValueKind)
{
    EXPECT_EQ(serde::from_value_kind(serde::ValueKind::STRING, POSTGRES_MAPPING), "TEXT");
    EXPECT_EQ(serde::from_value_kind(serde::ValueKind::BOOLEAN, POSTGRES_MAPPING), "BOOLEAN");
    EXPECT_EQ(serde::from_value_kind(serde::ValueKind::INT64, POSTGRES_MAPPING), "BIGINT");
    EXPECT_EQ(serde::from_value_kind(serde::ValueKind::UINT64, POSTGRES_MAPPING), "BIGINT");
    EXPECT_EQ(serde::from_value_kind(serde::ValueKind::INT32, POSTGRES_MAPPING), "INTEGER");
    EXPECT_EQ(serde::from_value_kind(serde::ValueKind::UINT32, POSTGRES_MAPPING), "INTEGER");
    EXPECT_EQ(
        serde::from_value_kind(serde::ValueKind::DOUBLE, POSTGRES_MAPPING),
        "DOUBLE PRECISION"
    );
    EXPECT_EQ(serde::from_value_kind(serde::ValueKind::FLOAT, POSTGRES_MAPPING), "REAL");
    EXPECT_EQ(serde::from_value_kind(serde::ValueKind::TIMESTAMP, POSTGRES_MAPPING), "BIGINT");
    EXPECT_EQ(serde::from_value_kind(serde::ValueKind::UUID, POSTGRES_MAPPING), "UUID");
    EXPECT_EQ(serde::from_value_kind(serde::ValueKind::OTHER, POSTGRES_MAPPING), "JSONB");

    EXPECT_EQ(serde::to_value_kind("TEXT", POSTGRES_MAPPING), serde::ValueKind::STRING);
    EXPECT_EQ(serde::to_value_kind("BIGINT", POSTGRES_MAPPING), serde::ValueKind::INT64);
    EXPECT_EQ(serde::to_value_kind("INTEGER", POSTGRES_MAPPING), serde::ValueKind::INT32);
    EXPECT_FALSE(serde::to_value_kind("UNKNOWN", POSTGRES_MAPPING).has_value());
}

enum class SqlStatus
{
    ACTIVE,
    DISABLED,
};

TEST_F(SqlTest, MapsEnumsToText)
{
    EXPECT_EQ(serde::ValueKindRules::of<SqlStatus>(), serde::ValueKind::STRING);
    EXPECT_EQ(serde::ValueKindRules::of<std::optional<SqlStatus>>(), serde::ValueKind::STRING);
    EXPECT_EQ(
        serde::from_value_kind(serde::ValueKindRules::of<SqlStatus>(), POSTGRES_MAPPING),
        "TEXT"
    );
    EXPECT_EQ(
        serde::from_value_kind(
            serde::ValueKindRules::of<std::optional<SqlStatus>>(),
            POSTGRES_MAPPING
        ),
        "TEXT"
    );
}

TEST_F(SqlTest, DescribeBuildsTheGenericRequest)
{
    const auto REQUEST = store.describe<SqlRecord>("create_table");

    EXPECT_EQ(REQUEST.op, "create_table");
    EXPECT_EQ(REQUEST.table_name, "records");
    EXPECT_EQ(REQUEST.pk_column, "id");
    ASSERT_EQ(REQUEST.columns.size(), 2U);
    EXPECT_EQ(REQUEST.columns[0].name, "id");
    EXPECT_TRUE(REQUEST.columns[0].primary_key);
    EXPECT_FALSE(REQUEST.columns[0].nullable);
    EXPECT_EQ(REQUEST.columns[1].name, "name");
    EXPECT_FALSE(REQUEST.columns[1].nullable);
}

TEST_F(SqlTest, CreateTable)
{
    const auto SQL = store.build_create_sql<SqlRecord>(POSTGRES_MAPPING);

    EXPECT_TRUE(SQL.contains("CREATE TABLE IF NOT EXISTS records"));
    EXPECT_TRUE(SQL.contains("id INTEGER PRIMARY KEY"));
    EXPECT_TRUE(SQL.contains("name TEXT NOT NULL"));
}

TEST_F(SqlTest, SelectByKey)
{
    const auto SQL = store.build_select_sql<SqlRecord>("42");

    EXPECT_TRUE(SQL.contains("SELECT row_to_json(row)"));
    EXPECT_TRUE(SQL.contains("WHERE id = '42'"));
}

TEST_F(SqlTest, SelectManyByKey)
{
    const std::array<std::string, 2> KEYS{"1", "2"};
    const auto SQL = store.build_select_many_sql<SqlRecord>(KEYS);

    EXPECT_TRUE(SQL.contains("json_agg(row_to_json(row))"));
    EXPECT_TRUE(SQL.contains("WHERE id IN ('1','2')"));
}

TEST_F(SqlTest, SelectAll)
{
    const auto SQL = store.build_select_all_sql<SqlRecord>();

    EXPECT_TRUE(SQL.contains("json_agg(row_to_json(row))"));
    EXPECT_TRUE(SQL.contains("FROM records row"));
}

TEST_F(SqlTest, InsertUsesJsonPayload)
{
    SqlRecord record;
    record.set_id(1);
    record.set_name("alice");

    const auto SQL = store.build_insert_sql(record);

    EXPECT_TRUE(SQL.contains("INSERT INTO records"));
    EXPECT_TRUE(SQL.contains("json_populate_record"));
    EXPECT_TRUE(SQL.contains("alice"));
}

TEST_F(SqlTest, InsertManyUsesJsonArray)
{
    SqlRecord first;
    first.set_id(1);
    first.set_name("alice");
    SqlRecord second;
    second.set_id(2);
    second.set_name("bob");

    const std::array<SqlRecord, 2> VALUES{first, second};
    const auto SQL = store.build_insert_many_sql<SqlRecord>(VALUES);

    EXPECT_TRUE(SQL.contains("json_populate_recordset"));
    EXPECT_TRUE(SQL.contains("alice"));
    EXPECT_TRUE(SQL.contains("bob"));
}

TEST_F(SqlTest, UpdateSkipsPrimaryKey)
{
    SqlRecord record;
    record.set_id(1);
    record.set_name("alice");

    const auto SQL = store.build_update_sql(record);

    EXPECT_TRUE(SQL.contains("SET name = src.name"));
    EXPECT_FALSE(SQL.contains("SET id = src.id"));
    EXPECT_TRUE(SQL.contains("WHERE target.id = src.id"));
}

TEST_F(SqlTest, UpsertUpdatesNonPrimaryColumns)
{
    SqlRecord record;
    record.set_id(1);
    record.set_name("alice");

    const auto SQL = store.build_upsert_sql(record);

    EXPECT_TRUE(SQL.contains("ON CONFLICT (id) DO UPDATE SET"));
    EXPECT_TRUE(SQL.contains("name = EXCLUDED.name"));
    EXPECT_FALSE(SQL.contains("id = EXCLUDED.id"));
}

TEST_F(SqlTest, DeleteByKey)
{
    const auto SQL = store.build_delete_sql<SqlRecord>("42");

    EXPECT_TRUE(SQL.contains("DELETE FROM records"));
    EXPECT_TRUE(SQL.contains("WHERE id = '42'"));
}

TEST_F(SqlTest, DeleteManyByKey)
{
    const std::array<std::string, 2> KEYS{"1", "2"};
    const auto SQL = store.build_delete_many_sql<SqlRecord>(KEYS);

    EXPECT_TRUE(SQL.contains("DELETE FROM records"));
    EXPECT_TRUE(SQL.contains("WHERE id IN ('1','2')"));
}

TEST_F(SqlTest, QueryOptionsComposeSelect)
{
    serde::QueryOptions options;
    options.add_join("JOIN other ON other.id = records.id")
        .add_where("records.name = 'alice'")
        .add_order_by("records.id", false)
        .set_limit(5);

    const auto SQL = store.build_query_sql<SqlRecord>(options);

    EXPECT_TRUE(SQL.contains("SELECT records.* FROM records"));
    EXPECT_TRUE(SQL.contains("JOIN other ON other.id = records.id"));
    EXPECT_TRUE(SQL.contains("WHERE records.name = 'alice'"));
    EXPECT_TRUE(SQL.contains("ORDER BY records.id DESC"));
    EXPECT_TRUE(SQL.contains("LIMIT 5"));
}

TEST_F(SqlTest, QueryFirstForcesLimitOne)
{
    serde::QueryOptions options;
    options.set_limit(10);

    const auto SQL = store.build_query_first_sql<SqlRecord>(options);

    EXPECT_TRUE(SQL.contains("LIMIT 1"));
    EXPECT_FALSE(SQL.contains("LIMIT 10"));
}

TEST_F(SqlTest, QueryOptionsExposeTheirState)
{
    serde::QueryOptions options;
    options.add_join("JOIN x").add_where("x = 1").add_order_by("x").set_limit(3);
    options.clear_limit();

    EXPECT_EQ(options.get_joins().size(), 1U);
    EXPECT_EQ(options.get_where_conditions().size(), 1U);
    EXPECT_EQ(options.get_order_by_clauses().size(), 1U);
    EXPECT_FALSE(options.get_limit().has_value());
}
