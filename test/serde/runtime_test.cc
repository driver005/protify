#include <gtest/gtest.h>

import std;
import interfaces;
import serde_runtime;

namespace {

class MockFormat final : public interfaces::ISerdeFormat
{
public:
    [[nodiscard]] std::string_view content_type() const noexcept override
    {
        return "application/test";
    }

    [[nodiscard]] std::string_view format_name() const noexcept override
    {
        return "test";
    }

    [[nodiscard]] std::expected<std::string, std::string>
    encode(const interfaces::Value&) const override
    {
        return std::string{"ok"};
    }

    [[nodiscard]] std::expected<interfaces::Value, std::string>
    decode(std::string_view) const override
    {
        return interfaces::Value{};
    }
};

constexpr std::array<interfaces::TypeMappingRule, 2> RULES{{
    {0, "TEXT"},
    {1, "BOOLEAN"},
}};

} // namespace

TEST(SerdeRuntime, AddFindAndClear)
{
    serde::SerdeRuntime runtime;
    MockFormat format;

    ASSERT_TRUE(runtime.add(format, RULES, nullptr));

    const auto* ENTRY = runtime.find("application/test");
    ASSERT_NE(ENTRY, nullptr);
    EXPECT_EQ(ENTRY->plugin, &format);
    EXPECT_EQ(ENTRY->mapping.size(), RULES.size());
    EXPECT_EQ(ENTRY->mapping.data(), RULES.data());
    EXPECT_EQ(ENTRY->data, nullptr);
    EXPECT_EQ(runtime.find("application/other"), nullptr);

    runtime.clear();
    EXPECT_EQ(runtime.find("application/test"), nullptr);
}

TEST(SerdeRuntime, DuplicateContentTypeIsRejected)
{
    serde::SerdeRuntime runtime;
    MockFormat first;
    MockFormat second;

    ASSERT_TRUE(runtime.add(first, RULES, nullptr));
    EXPECT_FALSE(runtime.add(second, RULES, nullptr));
    EXPECT_EQ(runtime.find("application/test")->plugin, &first);
}
