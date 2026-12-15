#include <gtest/gtest.h>

import std;
import interfaces;
import serde;

TEST(AppErrorKindFreeFunctions, KindNamesAreStableWireValues)
{
    EXPECT_EQ(std::format("{}", serde::AppErrorKind::INVALID_JSON), "INVALID_JSON");
    EXPECT_EQ(std::format("{}", serde::AppErrorKind::EMPTY_REQUEST), "EMPTY_REQUEST");
    EXPECT_EQ(std::format("{}", serde::AppErrorKind::RATE_LIMITED), "RATE_LIMITED");
    EXPECT_EQ(std::format("{}", serde::AppErrorKind::TIMEOUT), "TIMEOUT");
}

TEST(AppErrorKindFreeFunctions, KindsMapToTheirHttpStatus)
{
    using interfaces::io::types::Status;

    EXPECT_EQ(serde::to_status(serde::AppErrorKind::NOT_FOUND), Status::NOT_FOUND);
    EXPECT_EQ(serde::to_status(serde::AppErrorKind::FORBIDDEN), Status::FORBIDDEN);
    EXPECT_EQ(serde::to_status(serde::AppErrorKind::UNAUTHORIZED), Status::UNAUTHORIZED);
    EXPECT_EQ(serde::to_status(serde::AppErrorKind::ALREADY_EXISTS), Status::CONFLICT);
    EXPECT_EQ(serde::to_status(serde::AppErrorKind::INVALID_REQUEST), Status::BAD_REQUEST);
    EXPECT_EQ(serde::to_status(serde::AppErrorKind::INTERNAL_ERROR), Status::INTERNAL_SERVER_ERROR);
    EXPECT_EQ(serde::to_status(serde::AppErrorKind::RATE_LIMITED), Status::TOO_MANY_REQUESTS);
    EXPECT_EQ(serde::to_status(serde::AppErrorKind::TIMEOUT), Status::GATEWAY_TIMEOUT);
}
