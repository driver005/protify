#include <gtest/gtest.h>

import std;
import interfaces;
import serde;

TEST(AppErrorKindFreeFunctions, KindNamesAreStableWireValues)
{
    EXPECT_EQ(error::to_string(error::AppErrorKind::INVALID_JSON), "INVALID_JSON");
    EXPECT_EQ(error::to_string(error::AppErrorKind::EMPTY_REQUEST), "EMPTY_REQUEST");
    EXPECT_EQ(error::to_string(error::AppErrorKind::RATE_LIMITED), "RATE_LIMITED");
    EXPECT_EQ(error::to_string(error::AppErrorKind::TIMEOUT), "TIMEOUT");
}

TEST(AppErrorKindFreeFunctions, KindsMapToTheirHttpStatus)
{
    using interfaces::io::types::Status;

    EXPECT_EQ(error::to_status(error::AppErrorKind::NOT_FOUND), Status::NOT_FOUND);
    EXPECT_EQ(error::to_status(error::AppErrorKind::FORBIDDEN), Status::FORBIDDEN);
    EXPECT_EQ(error::to_status(error::AppErrorKind::UNAUTHORIZED), Status::UNAUTHORIZED);
    EXPECT_EQ(error::to_status(error::AppErrorKind::ALREADY_EXISTS), Status::CONFLICT);
    EXPECT_EQ(error::to_status(error::AppErrorKind::INVALID_REQUEST), Status::BAD_REQUEST);
    EXPECT_EQ(error::to_status(error::AppErrorKind::INTERNAL_ERROR), Status::INTERNAL_SERVER_ERROR);
    EXPECT_EQ(error::to_status(error::AppErrorKind::RATE_LIMITED), Status::TOO_MANY_REQUESTS);
    EXPECT_EQ(error::to_status(error::AppErrorKind::TIMEOUT), Status::GATEWAY_TIMEOUT);
}

TEST(AppErrorKindFreeFunctions, FormatterUsesWireName)
{
    EXPECT_EQ(std::format("{}", error::AppErrorKind::INVALID_JSON), "INVALID_JSON");
    EXPECT_EQ(std::format("{}", error::AppErrorKind::NOT_FOUND), "NOT_FOUND");
}
