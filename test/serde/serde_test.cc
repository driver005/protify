#include <gtest/gtest.h>

#include <rfl/json.hpp>

import std;
import interfaces;
import serde;

namespace serde::test_support {

// Minimal ISerdeFormat fixture — real JSON round-trip via rfl::json, no plugin machinery.
class MockJsonFormat final : public interfaces::ISerdeFormat
{
public:
    [[nodiscard]] std::string_view content_type() const noexcept override
    {
        return "application/json";
    }

    [[nodiscard]] std::string_view format_name() const noexcept override
    {
        return "mock-json";
    }

    [[nodiscard]] std::expected<std::string, std::string>
    encode(const rfl::Generic& value) const override
    {
        return rfl::json::write(value);
    }

    [[nodiscard]] std::expected<rfl::Generic, std::string>
    decode(std::string_view data) const override
    {
        auto result = rfl::json::read<rfl::Generic>(data);
        if (!result) {
            return std::unexpected{result.error().what()};
        }
        return *result;
    }
};

// Minimal ISerializable fixture with a numeric field, so from_map has a parse-failure path.
class NumericTestRecord
{
public:
    NumericTestRecord() = default;

    void set_count(int count)
    {
        m_count = count;
    }

    [[nodiscard]] int get_count() const noexcept
    {
        return m_count;
    }

private:
    int m_count{0};
};

class CoreTestRecord
{
public:
    CoreTestRecord() = default;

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

template<>
class serde::Serializable<serde::test_support::NumericTestRecord>
{
public:
    static constexpr auto fields()
    {
        return std::tuple{
            serde::FieldDesc<
                "count",
                &serde::test_support::NumericTestRecord::get_count,
                &serde::test_support::NumericTestRecord::set_count>{},
        };
    }
};

template<>
class serde::Serializable<serde::test_support::CoreTestRecord>
{
public:
    static constexpr auto fields()
    {
        return std::tuple{
            serde::FieldDesc<
                "id",
                &serde::test_support::CoreTestRecord::get_id,
                &serde::test_support::CoreTestRecord::set_id>{},
        };
    }
};

TEST(SerdeFormatRegistry, FindReturnsNullptrWhenNoFormatIsRegistered)
{
    serde::SerdeFormatRegistry registry;

    EXPECT_EQ(registry.find("application/json"), nullptr);
}

TEST(SerdeFormatRegistry, AddFormatRegistersFindableFormat)
{
    serde::SerdeFormatRegistry registry;
    registry.add_format(std::make_shared<serde::test_support::MockJsonFormat>());

    EXPECT_NE(registry.find("application/json"), nullptr);
    EXPECT_EQ(registry.find("application/toml"), nullptr);
}

TEST(SerdeFormatRegistry, AddNullFormatIsANoOp)
{
    serde::SerdeFormatRegistry registry;
    registry.add_format(nullptr);

    EXPECT_TRUE(registry.get_formats().empty());
}

TEST(SerdeFormatRegistry, GetFormatsReflectsRegistrationCount)
{
    serde::SerdeFormatRegistry registry;
    registry.add_format(std::make_shared<serde::test_support::MockJsonFormat>());

    EXPECT_EQ(registry.get_formats().size(), 1U);
}

TEST(SerdeFormatRegistry, ActivePointerRoundTripsIncludingClearingWithNullptr)
{
    serde::SerdeFormatRegistry registry;

    EXPECT_EQ(serde::SerdeFormatRegistry::get_active(), nullptr);

    serde::SerdeFormatRegistry::set_active(&registry);
    EXPECT_EQ(serde::SerdeFormatRegistry::get_active(), &registry);

    serde::SerdeFormatRegistry::set_active(nullptr);
    EXPECT_EQ(serde::SerdeFormatRegistry::get_active(), nullptr);
}

TEST(Ser, SerializeReturnsErrorPayloadWhenNoFormatRegistered)
{
    serde::SerdeFormatRegistry::set_active(nullptr);

    auto bytes = serde::Ser::serialize("application/json", std::string{"hi"});
    std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());

    EXPECT_TRUE(text.contains("error"));
    EXPECT_TRUE(text.contains("no format plugin loaded"));
}

TEST(Ser, SerializeDispatchesToRegisteredFormatEncode)
{
    serde::SerdeFormatRegistry registry;
    registry.add_format(std::make_shared<serde::test_support::MockJsonFormat>());
    serde::SerdeFormatRegistry::set_active(&registry);

    auto bytes = serde::Ser::serialize("application/json", std::string{"hi"});
    std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());

    EXPECT_EQ(text, R"("hi")");
    serde::SerdeFormatRegistry::set_active(nullptr);
}

TEST(Ser, DeserializeReturnsErrorWhenNoFormatRegistered)
{
    serde::SerdeFormatRegistry::set_active(nullptr);

    auto result = serde::Ser::deserialize<std::string>("application/json", R"("hi")");

    EXPECT_FALSE(result.has_value());
}

TEST(Ser, DeserializeDispatchesToRegisteredFormatDecode)
{
    serde::SerdeFormatRegistry registry;
    registry.add_format(std::make_shared<serde::test_support::MockJsonFormat>());
    serde::SerdeFormatRegistry::set_active(&registry);

    auto result = serde::Ser::deserialize<std::string>("application/json", R"("hi")");
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, "hi");

    serde::SerdeFormatRegistry::set_active(nullptr);
}

TEST(Ser, FromMapPopulatesFieldsPresentInInputMap)
{
    auto result =
        serde::Ser::from_map<serde::test_support::CoreTestRecord>({{"id", "abc123"}});

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->get_id(), "abc123");
}

TEST(Ser, FromMapLeavesAbsentFieldsAtTheirDefault)
{
    auto result = serde::Ser::from_map<serde::test_support::CoreTestRecord>({});

    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(result->get_id().empty());
}

TEST(Ser, FromMapFailsOnUnparseableField)
{
    auto result =
        serde::Ser::from_map<serde::test_support::NumericTestRecord>({{"count", "not-a-number"}});

    EXPECT_FALSE(result.has_value());
}

TEST(Ser, FromValueDecodesValueViaRflFromGeneric)
{
    serde::Value value = rfl::json::read<rfl::Generic>(R"("hi")").value();

    auto result = serde::Ser::from_value<std::string>(value);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, "hi");
}

TEST(Ser, EncodeJsonEncodesDirectlyBypassingRegistry)
{
    EXPECT_EQ(serde::Ser::encode_json(std::string{"hi"}), R"("hi")");
}

TEST(Ser, SerializeErrorWrapsMessageInMinimalErrorPayload)
{
    auto bytes = serde::Ser::serialize_error("application/json", "boom");
    std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());

    EXPECT_EQ(text, R"({"error":"boom"})");
}

TEST(Ser, SerializeRawPassesTextStraightThrough)
{
    auto bytes = serde::Ser::serialize_raw("application/json", "raw-text");
    std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());

    EXPECT_EQ(text, "raw-text");
}
