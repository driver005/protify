#include <gtest/gtest.h>

import std;
import interfaces;
import telemetry;

using namespace telemetry;

class RegistryFakeTracerProvider : public interfaces::ITracerProvider
{
public:
    [[nodiscard]] std::shared_ptr<interfaces::ISpan> start_span(
        std::string_view,
        interfaces::SpanKind,
        const interfaces::SpanContext&,
        std::span<const interfaces::Attribute>
    ) override
    {
        return nullptr;
    }
};

class RegistryFakeMeterProvider : public interfaces::IMeterProvider
{
public:
    [[nodiscard]] std::shared_ptr<interfaces::ICounter>
    create_counter(std::string_view, std::string_view, std::string_view) override
    {
        return nullptr;
    }

    [[nodiscard]] std::shared_ptr<interfaces::IHistogram>
    create_histogram(std::string_view, std::string_view, std::string_view) override
    {
        return nullptr;
    }
};

class RegistryFakeLogRecordProvider : public interfaces::ILogRecordProvider
{
public:
    void emit(const interfaces::LogRecord&) noexcept override {}
};

TEST(TracerRegistry, StartsEmpty)
{
    TracerRegistry registry;
    EXPECT_FALSE(registry.has_provider());
    EXPECT_TRUE(registry.get_providers().empty());
}

TEST(TracerRegistry, AddProviderRegistersAndNullIsNoOp)
{
    TracerRegistry registry;
    registry.add_provider(nullptr);
    EXPECT_FALSE(registry.has_provider());

    registry.add_provider(std::make_shared<RegistryFakeTracerProvider>());
    EXPECT_TRUE(registry.has_provider());
    EXPECT_EQ(registry.get_providers().size(), 1);
}

TEST(MeterRegistry, StartsEmpty)
{
    MeterRegistry registry;
    EXPECT_FALSE(registry.has_provider());
    EXPECT_TRUE(registry.get_providers().empty());
}

TEST(MeterRegistry, AddProviderRegistersAndNullIsNoOp)
{
    MeterRegistry registry;
    registry.add_provider(nullptr);
    EXPECT_FALSE(registry.has_provider());

    registry.add_provider(std::make_shared<RegistryFakeMeterProvider>());
    EXPECT_TRUE(registry.has_provider());
    EXPECT_EQ(registry.get_providers().size(), 1);
}

TEST(LogRecordRegistry, StartsEmpty)
{
    LogRecordRegistry registry;
    EXPECT_FALSE(registry.has_provider());
}

TEST(LogRecordRegistry, AddProviderRegistersAndNullIsNoOp)
{
    LogRecordRegistry registry;
    registry.add_provider(nullptr);
    EXPECT_FALSE(registry.has_provider());

    registry.add_provider(std::make_shared<RegistryFakeLogRecordProvider>());
    EXPECT_TRUE(registry.has_provider());
    EXPECT_EQ(registry.get_providers().size(), 1);
}

TEST(LogRecordRegistry, ClearDropsEveryProvider)
{
    LogRecordRegistry registry;
    registry.add_provider(std::make_shared<RegistryFakeLogRecordProvider>());
    EXPECT_TRUE(registry.has_provider());

    registry.clear();

    EXPECT_FALSE(registry.has_provider());
}
