#include <gtest/gtest.h>

import std;
import utils_queue;

TEST(QueueConsts, BlockSizeIsPowerOfTwo)
{
    EXPECT_EQ(BLOCK_SIZE, 64U);
    EXPECT_EQ(BLOCK_SIZE & (BLOCK_SIZE - 1), 0U);
}

TEST(QueueConsts, RefBitsPartitionTheWord)
{
    constexpr auto ALL = std::numeric_limits<std::size_t>::max();

    EXPECT_EQ(REFS_MASK & SHOULD_BE_ON_LIST, 0U);
    EXPECT_EQ(REFS_MASK | SHOULD_BE_ON_LIST, ALL);
    EXPECT_EQ(SHOULD_BE_ON_LIST, std::size_t{1} << (sizeof(std::size_t) * 8 - 1));
}
