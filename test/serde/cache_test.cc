#include <congelado/c_plugin.h>
#include <gtest/gtest.h>

import std;
import interfaces;
import mock_json_format;
import plugin_register;
import serde;

namespace serde::test_support {

// Minimal IConnectable fixture — one PK field so Cache can key on it.
class CacheTestRecord
{
public:
    CacheTestRecord() = default;

    void set_id(std::string id)
    {
        m_id = std::move(id);
    }

    [[nodiscard]] const std::string& get_id() const noexcept
    {
        return m_id;
    }

private:
    std::string m_id;
};

} // namespace serde::test_support

class CacheTest : public ::testing::Test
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
class serde::Serializable<serde::test_support::CacheTestRecord>
{
public:
    static constexpr auto fields()
    {
        return std::tuple{
            serde::FieldDesc<
                "id",
                &serde::test_support::CacheTestRecord::get_id,
                &serde::test_support::CacheTestRecord::set_id,
                serde::FieldOptions::init().with_db(serde::FieldOptionsDb::init().pk())>{},
        };
    }

    static constexpr std::string_view table_name()
    {
        return "core_test_records";
    }
};

TEST_F(CacheTest, PkStringExtractsStringifiedPrimaryKeyField)
{
    serde::test_support::CacheTestRecord record;
    record.set_id("abc123");

    EXPECT_EQ(store.pk_string(record), "abc123");
}

TEST_F(CacheTest, CacheKeyFromInstanceJoinsTableNameAndPkString)
{
    serde::test_support::CacheTestRecord record;
    record.set_id("abc123");

    EXPECT_EQ(store.cache_key(record), "core_test_records:abc123");
}

TEST_F(CacheTest, CacheKeyFromPkValueJoinsTableNameAndRawPk)
{
    EXPECT_EQ(
        store.cache_key<serde::test_support::CacheTestRecord>("xyz789"),
        "core_test_records:xyz789"
    );
}

TEST_F(CacheTest, CacheValueJsonEncodesTheInstance)
{
    serde::test_support::CacheTestRecord record;
    record.set_id("abc123");

    const std::string json = store.cache_value(record);
    EXPECT_TRUE(json.contains("abc123"));
}
