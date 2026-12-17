#include <gtest/gtest.h>

import std;
import router;

using router::RoutePath;

TEST(RoutePath, SplitMultiSegment)
{
    std::vector<std::string_view> segments;
    for (auto segment: RoutePath{"/users/42/posts"}.split()) {
        segments.emplace_back(segment);
    }

    ASSERT_EQ(segments.size(), 3U);
    EXPECT_EQ(segments[0], "users");
    EXPECT_EQ(segments[1], "42");
    EXPECT_EQ(segments[2], "posts");
}

TEST(RoutePath, SplitCollapsesConsecutiveSlashes)
{
    std::vector<std::string_view> segments;
    for (auto segment: RoutePath{"//foo//bar/"}.split()) {
        segments.emplace_back(segment);
    }

    ASSERT_EQ(segments.size(), 2U);
    EXPECT_EQ(segments[0], "foo");
    EXPECT_EQ(segments[1], "bar");
}

TEST(RoutePath, SplitEmptyPathYieldsNoSegments)
{
    std::vector<std::string_view> segments;
    for (auto segment: RoutePath{""}.split()) {
        segments.emplace_back(segment);
    }

    EXPECT_TRUE(segments.empty());
}

TEST(RoutePath, HashEmptyStringIsSeed)
{
    EXPECT_EQ(RoutePath{""}.hash(), 5'381U);
}

TEST(RoutePath, HashKnownValues)
{
    EXPECT_EQ(RoutePath{"a"}.hash(), 177'604U);
    EXPECT_EQ(RoutePath{"users"}.hash(), 183'638'951U);
    EXPECT_EQ(RoutePath{":id"}.hash(), 193'366'962U);
}

TEST(RoutePath, HashIsDeterministic)
{
    EXPECT_EQ(RoutePath{"same-input"}.hash(), RoutePath{"same-input"}.hash());
}
