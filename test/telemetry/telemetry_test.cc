#include <gtest/gtest.h>

import std;
import interfaces;
import telemetry;

using namespace telemetry;

class LoggerFacadeFakeLogger : public interfaces::ILogger
{
public:
    [[nodiscard]] std::string_view get_name() const noexcept override
    {
        return "fake";
    }

    void write(interfaces::LogLevel level, std::string_view message) noexcept override
    {
        m_last_level = level;
        m_last_message = std::string{message};
        ++m_write_count;
    }

    void error(std::string_view message) noexcept override
    {
        m_last_message = std::string{message};
        ++m_error_count;
    }

    interfaces::LogLevel m_last_level{interfaces::LogLevel::DEBUG};
    std::string m_last_message;
    int m_write_count{0};
    int m_error_count{0};
};

TEST(LoggerFacade, InfoRoutesThroughWriteWithNamePrefix)
{
    Telemetry telemetry;
    auto logger = std::make_shared<LoggerFacadeFakeLogger>();
    telemetry.loggers().add_logger(logger);

    telemetry.info("engine", "started with {} workers", 3);

    EXPECT_EQ(logger->m_write_count, 1);
    EXPECT_EQ(logger->m_error_count, 0);
    EXPECT_EQ(logger->m_last_level, interfaces::LogLevel::INFO);
    EXPECT_EQ(logger->m_last_message, "|engine| started with 3 workers");
}

TEST(LoggerFacade, ErrorRoutesThroughErrorNotWrite)
{
    Telemetry telemetry;
    auto logger = std::make_shared<LoggerFacadeFakeLogger>();
    telemetry.loggers().add_logger(logger);

    telemetry.error("engine", "boom");

    EXPECT_EQ(logger->m_error_count, 1);
    EXPECT_EQ(logger->m_write_count, 0);
    EXPECT_EQ(logger->m_last_message, "|engine| boom");
}

TEST(LoggerFacade, EveryRegisteredLoggerReceivesMessage)
{
    Telemetry telemetry;
    auto first = std::make_shared<LoggerFacadeFakeLogger>();
    auto second = std::make_shared<LoggerFacadeFakeLogger>();
    telemetry.loggers().add_logger(first);
    telemetry.loggers().add_logger(second);

    telemetry.warning("engine", "careful");

    EXPECT_EQ(first->m_write_count, 1);
    EXPECT_EQ(second->m_write_count, 1);
}

TEST(LoggerFacade, NoLoggerFallsBackToStderrWithoutThrowing)
{
    Telemetry telemetry;

    EXPECT_NO_THROW(telemetry.debug("engine", "no sink around"));
}

TEST(LoggerFacade, UnnamedInfoSkipsNamePrefix)
{
    Telemetry telemetry;
    auto logger = std::make_shared<LoggerFacadeFakeLogger>();
    telemetry.loggers().add_logger(logger);

    telemetry.log(interfaces::LogLevel::INFO, "plain message");

    EXPECT_EQ(logger->m_last_message, "plain message");
}
