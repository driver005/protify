#include <gtest/gtest.h>

import std;
import router;

TEST(RouteConfigEntry, CarriesDeclarativeRouteConfig)
{
    const router::RouteConfigEntry entry{"/posts", "GET", true};
    EXPECT_EQ(entry.path(), "/posts");
    EXPECT_EQ(entry.method(), "GET");
    EXPECT_TRUE(entry.enabled());

    router::RouteConfigEntry configured{"/posts", "GET", true};
    configured.set("auth", "true");

    const auto auth = configured.get("auth");
    ASSERT_TRUE(auth.has_value());
    EXPECT_EQ(*auth, "true");
    EXPECT_EQ(configured.config_count(), 1U);
}
