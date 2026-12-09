#include <gtest/gtest.h>

import std;
import utils_queue;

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

TEST(AtomicList, GetHeadReturnsTheLastAddedNode)
{
    AtomicList list;
    TestNode first{1};
    TestNode second{2};

    list.add(&first);
    list.add(&second);

    EXPECT_EQ(list.get_head(), &second);
}

TEST(AtomicList, TakeAllEmptiesTheList)
{
    AtomicList list;
    TestNode node{1};

    list.add(&node);

    EXPECT_EQ(list.take_all(), &node);
    EXPECT_EQ(list.get_head(), nullptr);
    EXPECT_EQ(list.try_get(), nullptr);
}

TEST(AtomicList, AdoptInstallsADetachedList)
{
    AtomicList source;
    AtomicList target;
    TestNode first{1};
    TestNode second{2};

    source.add(&first);
    source.add(&second);

    target.adopt(source.take_all());

    EXPECT_EQ(target.get_head(), &second);
    EXPECT_EQ(target.try_get(), &second);
    EXPECT_EQ(target.try_get(), &first);
}

TEST(AtomicList, NodeCanBeReaddedAfterPop)
{
    AtomicList list;
    TestNode node{1};

    list.add(&node);
    auto* popped = list.try_get();
    ASSERT_EQ(popped, &node);

    list.add(popped);

    EXPECT_EQ(list.try_get(), &node);
}

TEST(AtomicList, ConcurrentPopAndPushLosesNoNodes)
{
    constexpr std::size_t NODES = 1'000;
    constexpr std::size_t THREADS = 8;
    constexpr std::size_t LOOPS = 2'000;

    AtomicList list;
    std::vector<std::unique_ptr<TestNode>> nodes;
    nodes.reserve(NODES);

    for (std::size_t i = 0; i < NODES; ++i) {
        nodes.push_back(std::make_unique<TestNode>(static_cast<int>(i)));
        list.add(nodes.back().get());
    }

    std::vector<std::jthread> workers;
    workers.reserve(THREADS);

    for (std::size_t i = 0; i < THREADS; ++i) {
        workers.emplace_back(
            [&list]
            {
                for (std::size_t j = 0; j < LOOPS; ++j) {
                    if (auto* node = list.try_get()) {
                        std::this_thread::yield();
                        list.add(node);
                    }
                }
            }
        );
    }

    workers.clear();

    std::size_t count = 0;
    while (list.try_get() != nullptr) {
        ++count;
    }

    EXPECT_EQ(count, NODES);
}
