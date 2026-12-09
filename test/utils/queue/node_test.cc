#include <gtest/gtest.h>

import std;
import utils_queue;

static_assert(!std::is_copy_constructible_v<Node>);
static_assert(!std::is_copy_assignable_v<Node>);
static_assert(!std::is_move_constructible_v<Node>);
static_assert(!std::is_move_assignable_v<Node>);
static_assert(std::is_destructible_v<Node>);

TEST(Node, DefaultsToUnlinkedAndUnreferenced)
{
    Node node;

    EXPECT_EQ(node.m_next.load(), nullptr);
    EXPECT_EQ(node.m_refs.load(), 0U);
}

TEST(Node, CanStoreLinkAndRefcount)
{
    Node first;
    Node second;

    first.m_next.store(&second);
    first.m_refs.store(7);

    EXPECT_EQ(first.m_next.load(), &second);
    EXPECT_EQ(first.m_refs.load(), 7U);
}
