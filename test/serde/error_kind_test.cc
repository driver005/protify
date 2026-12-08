#include <gtest/gtest.h>

import interfaces;
import serde;

TEST(AppErrorKindName, KindNamesAreStableWireValues)
{
    EXPECT_EQ(error::AppErrorKindName{}(error::AppErrorKind::INVALID_JSON), "INVALID_JSON");
    EXPECT_EQ(error::AppErrorKindName{}(error::AppErrorKind::EMPTY_REQUEST), "EMPTY_REQUEST");
    EXPECT_EQ(error::AppErrorKindName{}(error::AppErrorKind::RATE_LIMITED), "RATE_LIMITED");
    EXPECT_EQ(error::AppErrorKindName{}(error::AppErrorKind::TIMEOUT), "TIMEOUT");
}

TEST(AppErrorStatus, KindsMapToTheirHttpStatus)
{
    using interfaces::io::types::Status;

    EXPECT_EQ(error::AppErrorStatus{}(error::AppErrorKind::NOT_FOUND), Status::NOT_FOUND);
    EXPECT_EQ(error::AppErrorStatus{}(error::AppErrorKind::FORBIDDEN), Status::FORBIDDEN);
    EXPECT_EQ(error::AppErrorStatus{}(error::AppErrorKind::UNAUTHORIZED), Status::UNAUTHORIZED);
    EXPECT_EQ(error::AppErrorStatus{}(error::AppErrorKind::ALREADY_EXISTS), Status::CONFLICT);
    EXPECT_EQ(error::AppErrorStatus{}(error::AppErrorKind::INVALID_REQUEST), Status::BAD_REQUEST);
    EXPECT_EQ(
        error::AppErrorStatus{}(error::AppErrorKind::INTERNAL_ERROR),
        Status::INTERNAL_SERVER_ERROR
    );
    EXPECT_EQ(
        error::AppErrorStatus{}(error::AppErrorKind::RATE_LIMITED),
        Status::TOO_MANY_REQUESTS
    );
    EXPECT_EQ(error::AppErrorStatus{}(error::AppErrorKind::TIMEOUT), Status::GATEWAY_TIMEOUT);
}
