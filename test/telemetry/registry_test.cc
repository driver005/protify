#include <gtest/gtest.h>

import std;
import interfaces;
import telemetry;

using namespace telemetry;

class LoggerRegistryFakeLogger : public interfaces::ILogger
{
public:
    [[nodiscard]] std::string_view get_name() const noexcept override
    {
        return "fake";
    }

    void write(interfaces::LogLevel, std::string_view) noexcept override {}

    void error(std::string_view) noexcept override {}
};

TEST(LoggerRegistry, StartsEmpty)
{
    LoggerRegistry registry;
    EXPECT_FALSE(registry.has_logger());
    EXPECT_TRUE(registry.get_loggers().empty());
}

TEST(LoggerRegistry, AddLoggerRegistersLogger)
{
    LoggerRegistry registry;
    registry.add_logger(std::make_shared<LoggerRegistryFakeLogger>());

    EXPECT_TRUE(registry.has_logger());
    EXPECT_EQ(registry.get_loggers().size(), 1);
}

TEST(LoggerRegistry, AddLoggerIgnoresNull)
{
    LoggerRegistry registry;
    registry.add_logger(nullptr);

    EXPECT_FALSE(registry.has_logger());
}

TEST(LoggerRegistry, MultipleLoggersAccumulateInOrder)
{
    LoggerRegistry registry;
    auto first = std::make_shared<LoggerRegistryFakeLogger>();
    auto second = std::make_shared<LoggerRegistryFakeLogger>();
    registry.add_logger(first);
    registry.add_logger(second);

    EXPECT_EQ(registry.get_loggers().size(), 2);
    EXPECT_EQ(registry.get_loggers()[0], first);
    EXPECT_EQ(registry.get_loggers()[1], second);
}

TEST(LoggerRegistry, SetActiveGetActiveRoundTrip)
{
    auto* previous = LoggerRegistry::get_active();

    LoggerRegistry registry;
    LoggerRegistry::set_active(&registry);
    EXPECT_EQ(LoggerRegistry::get_active(), &registry);

    LoggerRegistry::set_active(nullptr);
    EXPECT_EQ(LoggerRegistry::get_active(), nullptr);

    LoggerRegistry::set_active(previous);
}
