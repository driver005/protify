#include <gtest/gtest.h>

import contract;

using namespace contract;

TEST(NodeLeaf, EmptyValue)
{
    Node<false> leaf;
    EXPECT_EQ(leaf.get_value(), 0U);
}

TEST(NodeLeaf, ScheduleSetsBit)
{
    Node<false> leaf;
    leaf.schedule(3);
    EXPECT_EQ(leaf.get_value(), (1ULL << 3));
}

TEST(NodeLeaf, DescheduleClearsBit)
{
    Node<false> leaf;
    leaf.schedule(3);
    leaf.deschedule(3);
    EXPECT_EQ(leaf.get_value(), 0U);
}

TEST(NodeLeaf, SelectChildIndexFindsBit)
{
    Node<false> leaf;
    leaf.schedule(7);
    std::uint64_t bias = 0;
    auto found = leaf.select_child_index(bias);
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(*found, 7U);
}

TEST(NodeLeaf, SelectChildIndexEmpty)
{
    Node<false> leaf;
    std::uint64_t bias = 0;
    EXPECT_FALSE(leaf.select_child_index(bias).has_value());
}

TEST(SignalTree, SequentialIds)
{
    SignalTree<512> tree;
    EXPECT_EQ(tree.free_contract_id(), 0U);
    EXPECT_EQ(tree.free_contract_id(), 1U);
    EXPECT_EQ(tree.free_contract_id(), 2U);
}

TEST(SignalTree, ExhaustedCapacityThrows)
{
    SignalTree<512> tree;
    for (std::size_t i = 0; i < 512; ++i) {
        [[maybe_unused]] auto id = tree.free_contract_id();
    }
    EXPECT_THROW((void)tree.free_contract_id(), std::runtime_error);
}

TEST(SignalTree, OutOfRangeThrows)
{
    SignalTree<512> tree;
    EXPECT_THROW(tree.schedule(512), std::out_of_range);
    EXPECT_THROW(tree.deschedule(512), std::out_of_range);
}

TEST(SignalTree, NextFindsScheduledId)
{
    SignalTree<512> tree;
    tree.schedule(42);
    std::uint64_t bias = 0;
    auto found = tree.next(bias);
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(*found, 42U);

    tree.deschedule(42);
    std::uint64_t bias_again = 0;
    EXPECT_FALSE(tree.next(bias_again).has_value());
}
