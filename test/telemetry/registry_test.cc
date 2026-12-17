#include <gtest/gtest.h>

import std;
import interfaces;
import telemetry;

using namespace telemetry;

class RegistryFakeLogger : public interfaces::ILogger
{
public:
    [[nodiscard]] std::string_view get_name() const noexcept override
    {
        return "fake";
    }

    void write(interfaces::LogLevel, std::string_view) noexcept override {}

    void error(std::string_view) noexcept override {}
};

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

TEST(Registry, StartsEmpty)
{
    Registry registry;
    EXPECT_TRUE(registry.loggers().empty());
    EXPECT_TRUE(registry.tracer_providers().empty());
    EXPECT_TRUE(registry.meter_providers().empty());
    EXPECT_TRUE(registry.log_record_providers().empty());
}

TEST(Registry, RegistersAllSinkKinds)
{
    Registry registry;
    auto logger = std::make_shared<RegistryFakeLogger>();
    registry.add_logger(logger);
    registry.add_logger(nullptr);
    auto tracer = std::make_shared<RegistryFakeTracerProvider>();
    auto meter = std::make_shared<RegistryFakeMeterProvider>();
    auto logs = std::make_shared<RegistryFakeLogRecordProvider>();
    registry.add_tracer_provider(tracer);
    registry.add_meter_provider(meter);
    registry.add_log_record_provider(logs);

    EXPECT_EQ(registry.loggers().size(), 1U);
    EXPECT_EQ(registry.loggers()[0], logger);
    EXPECT_EQ(registry.tracer_providers().size(), 1U);
    EXPECT_EQ(registry.tracer_providers()[0], tracer);
    EXPECT_EQ(registry.meter_providers().size(), 1U);
    EXPECT_EQ(registry.meter_providers()[0], meter);
    EXPECT_EQ(registry.log_record_providers().size(), 1U);
    EXPECT_EQ(registry.log_record_providers()[0], logs);
}

TEST(Registry, ClearDropsEverything)
{
    Registry registry;
    registry.add_logger(std::make_shared<RegistryFakeLogger>());
    registry.add_tracer_provider(std::make_shared<RegistryFakeTracerProvider>());
    registry.add_meter_provider(std::make_shared<RegistryFakeMeterProvider>());
    registry.add_log_record_provider(std::make_shared<RegistryFakeLogRecordProvider>());

    registry.clear();

    EXPECT_TRUE(registry.loggers().empty());
    EXPECT_TRUE(registry.tracer_providers().empty());
    EXPECT_TRUE(registry.meter_providers().empty());
    EXPECT_TRUE(registry.log_record_providers().empty());
}
