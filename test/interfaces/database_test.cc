#include <gtest/gtest.h>

import std;
import interfaces;
import shared;

namespace {

class MockDatabase final : public interfaces::IDatabase
{
public:
    [[nodiscard]] std::string_view backend_name() const noexcept override
    {
        return "mock";
    }

    void create(std::string_view payload, shared::QueryReadFn&& result) noexcept override
    {
        record("create", payload, std::move(result));
    }

    void query(std::string_view payload, shared::QueryReadFn&& result) noexcept override
    {
        record("query", payload, std::move(result));
    }

    void insert(std::string_view payload, shared::QueryReadFn&& result) noexcept override
    {
        record("insert", payload, std::move(result));
    }

    void update(std::string_view payload, shared::QueryReadFn&& result) noexcept override
    {
        record("update", payload, std::move(result));
    }

    void remove(std::string_view payload, shared::QueryReadFn&& result) noexcept override
    {
        record("remove", payload, std::move(result));
    }

    std::string last_operation{};
    std::string last_payload{};
    std::string last_result{};

private:
    void record(std::string_view operation, std::string_view payload, shared::QueryReadFn&& result)
    {
        last_operation = std::string{operation};
        last_payload = std::string{payload};
        if (result) {
            result("ok");
        }
    }
};

} // namespace

TEST(IDatabase, DefaultsToConnected)
{
    MockDatabase database;
    EXPECT_TRUE(database.is_connected());
}

TEST(IDatabase, ReportsBackendName)
{
    MockDatabase database;
    EXPECT_EQ(database.backend_name(), "mock");
}

TEST(IDatabase, QueryForwardsPayloadAndResult)
{
    MockDatabase database;
    std::string result;

    database.query(
        "SELECT 1",
        [&](std::string_view value)
        {
            result = std::string{value};
        }
    );

    EXPECT_EQ(database.last_operation, "query");
    EXPECT_EQ(database.last_payload, "SELECT 1");
    EXPECT_EQ(result, "ok");
}

TEST(IDatabase, CreateForwards)
{
    MockDatabase database;
    std::string result;

    database.create(
        "CREATE TABLE t (id INT)",
        [&](std::string_view value)
        {
            result = std::string{value};
        }
    );

    EXPECT_EQ(database.last_operation, "create");
    EXPECT_EQ(database.last_payload, "CREATE TABLE t (id INT)");
    EXPECT_EQ(result, "ok");
}

TEST(IDatabase, InsertUpdateAndRemoveForward)
{
    MockDatabase database;
    int calls = 0;

    database.insert(
        "INSERT",
        [&](std::string_view)
        {
            ++calls;
        }
    );
    database.update(
        "UPDATE",
        [&](std::string_view)
        {
            ++calls;
        }
    );
    database.remove(
        "DELETE",
        [&](std::string_view)
        {
            ++calls;
        }
    );

    EXPECT_EQ(calls, 3);
    EXPECT_EQ(database.last_operation, "remove");
    EXPECT_EQ(database.last_payload, "DELETE");
}
