#include <congelado/c_plugin.h>
#include <gtest/gtest.h>
#include <rfl/json.hpp>

import std;
import interfaces;
import plugin_register;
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

TEST(PluginRegister, EmptyRegisterHasNoSerdeFormats)
{
    plugin::PluginRegister::instance().clear();

    EXPECT_TRUE(
        plugin::PluginRegister::instance().all_with_capability(CONGELADO_CAP_SERDE).empty()
    );
}

TEST(PluginRegister, SetInterfaceRegistersCapabilityHandle)
{
    plugin::PluginRegister::instance().clear();
    serde::test_support::MockJsonFormat format;

    plugin::PluginRegister::instance().set_interface("mock-json", CONGELADO_CAP_SERDE, &format);

    EXPECT_EQ(plugin::PluginRegister::instance().find_capability(CONGELADO_CAP_SERDE), &format);
    EXPECT_EQ(
        plugin::PluginRegister::instance().all_with_capability(CONGELADO_CAP_SERDE).size(),
        1U
    );

    plugin::PluginRegister::instance().clear();
}

TEST(PluginRegister, RemoveDropsEntry)
{
    plugin::PluginRegister::instance().clear();
    serde::test_support::MockJsonFormat format;
    plugin::PluginRegister::instance().set_interface("mock-json", CONGELADO_CAP_SERDE, &format);

    plugin::PluginRegister::instance().remove("mock-json");

    EXPECT_TRUE(
        plugin::PluginRegister::instance().all_with_capability(CONGELADO_CAP_SERDE).empty()
    );
}

TEST(Serde, SerializeReturnsErrorPayloadWhenNoFormatRegistered)
{
    serde::SerdeRuntime runtime;
    serde::Serde service{runtime};

    auto bytes = service.serialize("application/json", std::string{"hi"});
    std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());

    EXPECT_TRUE(text.contains("error"));
    EXPECT_TRUE(text.contains("no format plugin loaded"));
}

TEST(Serde, SerializeDispatchesToRegisteredFormatEncode)
{
    serde::test_support::MockJsonFormat format;
    serde::SerdeRuntime runtime;
    ASSERT_TRUE(runtime.add(format, {}));
    serde::Serde service{runtime};

    auto bytes = service.serialize("application/json", std::string{"hi"});
    std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());

    EXPECT_EQ(text, R"("hi")");
}

TEST(Serde, DeserializeReturnsErrorWhenNoFormatRegistered)
{
    serde::SerdeRuntime runtime;
    serde::Serde service{runtime};

    auto result = service.deserialize<std::string>("application/json", R"("hi")");

    EXPECT_FALSE(result.has_value());
}

TEST(Serde, DeserializeDispatchesToRegisteredFormatDecode)
{
    serde::test_support::MockJsonFormat format;
    serde::SerdeRuntime runtime;
    ASSERT_TRUE(runtime.add(format, {}));
    serde::Serde service{runtime};

    auto result = service.deserialize<std::string>("application/json", R"("hi")");
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, "hi");
}

TEST(Serde, FromMapPopulatesFieldsPresentInInputMap)
{
    serde::SerdeRuntime runtime;
    serde::Serde service{runtime};

    auto result = service.from_map<serde::test_support::CoreTestRecord>({{"id", "abc123"}});

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->get_id(), "abc123");
}

TEST(Serde, FromMapLeavesAbsentFieldsAtTheirDefault)
{
    serde::SerdeRuntime runtime;
    serde::Serde service{runtime};

    auto result = service.from_map<serde::test_support::CoreTestRecord>({});

    ASSERT_TRUE(result.has_value());
    EXPECT_TRUE(result->get_id().empty());
}

TEST(Serde, FromMapFailsOnUnparseableField)
{
    serde::SerdeRuntime runtime;
    serde::Serde service{runtime};

    auto result =
        service.from_map<serde::test_support::NumericTestRecord>({{"count", "not-a-number"}});

    EXPECT_FALSE(result.has_value());
}

TEST(Serde, FromValueDecodesValueViaRflFromGeneric)
{
    serde::SerdeRuntime runtime;
    serde::Serde service{runtime};
    serde::Value value = rfl::json::read<rfl::Generic>(R"("hi")").value();

    auto result = service.from_value<std::string>(value);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, "hi");
}

TEST(Store, EncodeJsonUsesLoadedJsonPlugin)
{
    serde::test_support::MockJsonFormat format;
    serde::SerdeRuntime runtime;
    ASSERT_TRUE(runtime.add(format, {}));
    serde::Serde service{runtime};

    serde::Store store{service};
    EXPECT_EQ(store.encode_json(std::string{"hi"}), R"("hi")");
}

TEST(Serde, SerializeErrorWrapsMessageInMinimalErrorPayload)
{
    serde::SerdeRuntime runtime;
    serde::Serde service{runtime};

    auto bytes = service.serialize_error("application/json", "boom");
    std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());

    EXPECT_EQ(text, R"({"error":"boom"})");
}

TEST(Serde, SerializeRawPassesTextStraightThrough)
{
    serde::SerdeRuntime runtime;
    serde::Serde service{runtime};

    auto bytes = service.serialize_raw("application/json", "raw-text");
    std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());

    EXPECT_EQ(text, "raw-text");
}

TEST(Serde, ModelCodecRoundTripsAndValidatesModel)
{
    serde::test_support::MockJsonFormat format;
    serde::SerdeRuntime runtime;
    ASSERT_TRUE(runtime.add(format, {}));
    serde::Serde service{runtime};
    serde::ModelCodec<serde::test_support::CoreTestRecord> codec{service};

    serde::test_support::CoreTestRecord record;
    record.set_id("abc123");

    const auto encoded = codec.serialize(record);
    ASSERT_TRUE(encoded.has_value());
    EXPECT_TRUE(encoded->contains("abc123"));

    const auto decoded = codec.to_model("application/json", *encoded);
    ASSERT_TRUE(decoded.has_value());
    EXPECT_EQ(decoded->get_id(), "abc123");

    EXPECT_TRUE(codec.validate(record).has_value());
    EXPECT_EQ(serde::ModelSchema<serde::test_support::CoreTestRecord>::field_count(), 1U);
}
