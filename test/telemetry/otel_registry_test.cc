#include <gtest/gtest.h>

import std;
import interfaces;
import telemetry;

using namespace telemetry;

class OtelRegistryFakeTracerProvider : public interfaces::ITracerProvider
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

class OtelRegistryFakeMeterProvider : public interfaces::IMeterProvider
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

class OtelRegistryFakeLogRecordProvider : public interfaces::ILogRecordProvider
{
public:
    void emit(const interfaces::LogRecord&) noexcept override {}
};

TEST(RegistryOtel, TracerProviderRegistration)
{
    Registry registry;
    registry.add_tracer_provider(nullptr);
    EXPECT_TRUE(registry.tracer_providers().empty());
    registry.add_tracer_provider(std::make_shared<OtelRegistryFakeTracerProvider>());
    EXPECT_EQ(registry.tracer_providers().size(), 1U);
}

TEST(RegistryOtel, MeterProviderRegistration)
{
    Registry registry;
    registry.add_meter_provider(nullptr);
    EXPECT_TRUE(registry.meter_providers().empty());
    registry.add_meter_provider(std::make_shared<OtelRegistryFakeMeterProvider>());
    EXPECT_EQ(registry.meter_providers().size(), 1U);
}

TEST(RegistryOtel, LogRecordProviderRegistrationAndClear)
{
    Registry registry;
    registry.add_log_record_provider(nullptr);
    EXPECT_TRUE(registry.log_record_providers().empty());
    registry.add_log_record_provider(std::make_shared<OtelRegistryFakeLogRecordProvider>());
    EXPECT_EQ(registry.log_record_providers().size(), 1U);
    registry.clear_log_records();
    EXPECT_TRUE(registry.log_record_providers().empty());
}
