#include <gtest/gtest.h>

import router;

TEST(RedirectRule, MatchesPrefixAndBuildsTarget)
{
    const router::RedirectRule rule{"/old", "/new", 302};

    EXPECT_TRUE(rule.matches("/old/post"));
    EXPECT_FALSE(rule.matches("/other"));
    EXPECT_EQ(rule.target("/old/post"), "/new/post");
    EXPECT_EQ(rule.status(), 302);
}
