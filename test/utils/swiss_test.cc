#include <gtest/gtest.h>

import std;
import hashmap;

using hashmap::swiss::SwissHashMap;

TEST(SwissHashMap, StartsEmpty)
{
    SwissHashMap<std::string, int> map;
    EXPECT_TRUE(map.empty());
    EXPECT_EQ(map.size(), 0);
    EXPECT_FALSE(map.find("missing").has_value());
}

TEST(SwissHashMap, InsertThenFindRoundTrips)
{
    SwissHashMap<std::string, int> map;
    map.insert("a", 1);

    EXPECT_FALSE(map.empty());
    EXPECT_EQ(map.size(), 1);
    EXPECT_EQ(map.find("a"), 1);
}

TEST(SwissHashMap, UpsertInsertsNewKeysAndUpdatesExisting)
{
    SwissHashMap<std::string, int> map;

    auto inserted = map.upsert("a", 1);
    EXPECT_TRUE(inserted.value());
    EXPECT_EQ(map.find("a"), 1);

    auto updated = map.upsert("a", 2);
    EXPECT_FALSE(updated.value());
    EXPECT_EQ(map.find("a"), 2);
    EXPECT_EQ(map.size(), 1);
}

TEST(SwissHashMap, EraseRemovesEntry)
{
    SwissHashMap<std::string, int> map;
    map.insert("a", 1);
    map.erase("a");

    EXPECT_TRUE(map.empty());
    EXPECT_FALSE(map.find("a").has_value());
}

TEST(SwissHashMap, ClearEmptiesTableButKeepsItUsable)
{
    SwissHashMap<std::string, int> map;
    map.insert("a", 1);
    map.insert("b", 2);
    map.clear();

    EXPECT_TRUE(map.empty());
    map.insert("c", 3);
    EXPECT_EQ(map.find("c"), 3);
}

TEST(SwissHashMap, GrowsPastInitialCapacityKeepingEveryEntry)
{
    SwissHashMap<int, int> map;
    for (int i = 0; i < 500; ++i) {
        map.insert(i, i * 2);
    }

    EXPECT_EQ(map.size(), 500);
    EXPECT_EQ(map.find(0), 0);
    EXPECT_EQ(map.find(250), 500);
    EXPECT_EQ(map.find(499), 998);
}

TEST(SwissHashMap, IterationVisitsEveryLiveEntryOnce)
{
    SwissHashMap<int, int> map;
    map.insert(1, 10);
    map.insert(2, 20);
    map.insert(3, 30);

    std::size_t count = 0;
    int sum = 0;
    for (auto& entry: map) {
        ++count;
        sum += entry.value();
    }

    EXPECT_EQ(count, 3);
    EXPECT_EQ(sum, 60);
}
