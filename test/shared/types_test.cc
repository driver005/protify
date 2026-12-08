#include <gtest/gtest.h>

import std;
import shared;

using namespace shared;

TEST(ByteRangeConcepts, ByteRangeReader)
{
    EXPECT_TRUE(ByteRangeReader<std::vector<std::byte>>);
    EXPECT_TRUE((ByteRangeReader<std::array<std::byte, 4>>));
    EXPECT_FALSE(ByteRangeReader<std::vector<int>>);
}

TEST(ByteRangeConcepts, ByteRangeWriter)
{
    EXPECT_TRUE(ByteRangeWriter<std::vector<std::byte>>);
    EXPECT_FALSE(ByteRangeWriter<const std::vector<std::byte>>);
}

TEST(ByteRangeConcepts, ByteIteratorReader)
{
    EXPECT_TRUE(ByteIteratorReader<std::vector<std::byte>::iterator>);
    EXPECT_TRUE(ByteIteratorReader<std::vector<std::byte>::const_iterator>);
    EXPECT_FALSE(ByteIteratorReader<std::vector<int>::iterator>);
}

TEST(ByteRangeConcepts, ByteIteratorWriter)
{
    EXPECT_TRUE(ByteIteratorWriter<std::vector<std::byte>::iterator>);
    EXPECT_FALSE(ByteIteratorWriter<std::vector<std::byte>::const_iterator>);
}
