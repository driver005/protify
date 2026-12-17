#include <cerrno>

#include <gtest/gtest.h>

import std;
import utils_errno_translator;

using utils::ErrnoTranslator;

TEST(ErrnoTranslator, KnownCodesMapToSpecificDescriptions)
{
    EXPECT_TRUE(ErrnoTranslator{}.describe_errno(EPIPE).starts_with("Broken pipe"));
    EXPECT_TRUE(ErrnoTranslator{}.describe_errno(ECONNRESET).starts_with("Connection reset"));
    EXPECT_TRUE(ErrnoTranslator{}.describe_errno(ETIMEDOUT).starts_with("Connection timed out"));
}

TEST(ErrnoTranslator, ZeroIsSslSyscallSpecialCase)
{
    EXPECT_TRUE(ErrnoTranslator{}.describe_errno(0).starts_with("No errno set"));
}

TEST(ErrnoTranslator, UnmappedCodesFallBackToUnknown)
{
    EXPECT_EQ(ErrnoTranslator{}.describe_errno(-999'999), "Unknown error");
}
