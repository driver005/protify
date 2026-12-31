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

    void write(interfaces::LogLevel, std::string_view message) noexcept override
    {
        m_last = std::string{message};
    }

    void error(std::string_view message) noexcept override
    {
        m_last = std::string{message};
    }

    std::string m_last{};
};

TEST(TelemetryLoggers, AddLoggerReceivesMessages)
{
    Telemetry telemetry;
    auto logger = std::make_shared<RegistryFakeLogger>();
    telemetry.add_logger(logger);
    telemetry.add_logger(nullptr);

    telemetry.info("test", "hello");

    EXPECT_EQ(logger->m_last, "|test| hello");
}

TEST(TelemetryLoggers, ClearDropsLoggers)
{
    Telemetry telemetry;
    auto logger = std::make_shared<RegistryFakeLogger>();
    telemetry.add_logger(logger);
    telemetry.clear_loggers();

    telemetry.info("test", "dropped");

    EXPECT_TRUE(logger->m_last.empty());
}
