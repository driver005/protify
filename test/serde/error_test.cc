#include <gtest/gtest.h>

import std;
import serde;

TEST(AppError, BuilderSetsKindNameAndMessage)
{
    const auto err = error::AppErrorBuilder{}(serde::AppErrorKind::INVALID_JSON, "invalid JSON");

    EXPECT_EQ(err.get_kind_name(), "INVALID_JSON");
    EXPECT_EQ(err.get_message(), "invalid JSON");
}
