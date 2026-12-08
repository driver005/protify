#include <gtest/gtest.h>

import interfaces;

using interfaces::LogLevel;
using interfaces::to_string;

TEST(LogLevel, ToString)
{
    EXPECT_EQ(to_string(LogLevel::DEBUG), "DEBUG");
    EXPECT_EQ(to_string(LogLevel::INFO), "INFO");
    EXPECT_EQ(to_string(LogLevel::IMPORTANT), "IMPORTANT");
    EXPECT_EQ(to_string(LogLevel::WARNING), "WARNING");
    EXPECT_EQ(to_string(LogLevel::ERROR), "ERROR");
    EXPECT_EQ(to_string(LogLevel::FATAL), "FATAL");
}

TEST(LogLevel, ToStringFallsBackToUnknown)
{
    auto bogus = static_cast<LogLevel>(255);
    EXPECT_EQ(to_string(bogus), "UNKNOWN");
}
