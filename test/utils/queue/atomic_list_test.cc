#include <gtest/gtest.h>

import std;
import utils_queue_node;
import utils_queue_atomic_list;

namespace {

struct TestNode : Node
{
    explicit TestNode(int value) :
        value{value}
    {
    }

    int value{0};
};

} // namespace

TEST(AtomicList, PopReturnsNullWhenEmpty)
{
    AtomicList list;
    EXPECT_EQ(list.try_get(), nullptr);
}

TEST(AtomicList, AddThenPopRoundTrips)
{
    AtomicList list;
    TestNode node{1};

    list.add(&node);

    EXPECT_EQ(list.try_get(), &node);
    EXPECT_EQ(list.try_get(), nullptr);
}

TEST(AtomicList, AddIsLifo)
{
    AtomicList list;
    TestNode first{1};
    TestNode second{2};

    list.add(&first);
    list.add(&second);

    EXPECT_EQ(list.try_get(), &second);
    EXPECT_EQ(list.try_get(), &first);
}

TEST(AtomicList, TakeAllDetachesTheList)
{
    AtomicList list;
    TestNode first{1};
    TestNode second{2};

    list.add(&first);
    list.add(&second);

    auto* head = list.take_all();

    EXPECT_NE(head, nullptr);
    EXPECT_EQ(list.try_get(), nullptr);
}
