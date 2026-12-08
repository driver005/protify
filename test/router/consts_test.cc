#include <gtest/gtest.h>

import router;

TEST(RouterConsts, SentinelsAreAllBitsSet)
{
    EXPECT_EQ(router::NO_CHILDREN, 0xFF'FF);
    EXPECT_EQ(router::HANDLER_MASK[0], 0xFF'FF);
}
