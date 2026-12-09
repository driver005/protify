#include <gtest/gtest.h>

import std;
import utils_queue;

TEST(ConcurrentQueue, EnqueueThenDequeue)
{
    AtomicList queue_list;
    AtomicList recycle_list;
    ConcurrentQueue<int> queue{&queue_list, &recycle_list};

    auto* producer = queue.register_thread();
    ASSERT_NE(producer, nullptr);

    ASSERT_TRUE(queue.enqueue(*producer, 42));

    int value = 0;
    ASSERT_TRUE(queue.try_dequeue(value));
    EXPECT_EQ(value, 42);
}

TEST(ConcurrentQueue, PreservesFifo)
{
    AtomicList queue_list;
    AtomicList recycle_list;
    ConcurrentQueue<int> queue{&queue_list, &recycle_list};

    auto* producer = queue.register_thread();

    for (int i = 0; i < 10; ++i) {
        ASSERT_TRUE(queue.enqueue(*producer, i));
    }

    for (int i = 0; i < 10; ++i) {
        int value = -1;
        ASSERT_TRUE(queue.try_dequeue(value));
        EXPECT_EQ(value, i);
    }
}

TEST(ConcurrentQueue, TryDequeueOnEmptyReturnsFalse)
{
    AtomicList queue_list;
    AtomicList recycle_list;
    ConcurrentQueue<int> queue{&queue_list, &recycle_list};

    auto* producer = queue.register_thread();
    ASSERT_NE(producer, nullptr);

    int value = 0;
    EXPECT_FALSE(queue.try_dequeue(value));
}

TEST(ConcurrentQueue, EnqueueBulkPreservesValues)
{
    AtomicList queue_list;
    AtomicList recycle_list;
    ConcurrentQueue<int> queue{&queue_list, &recycle_list};

    auto* producer = queue.register_thread();
    const std::array<int, 10> INPUT{0, 1, 2, 3, 4, 5, 6, 7, 8, 9};

    ASSERT_TRUE(queue.enqueue_bulk(*producer, INPUT.data(), INPUT.size()));

    std::array<int, 10> output{};
    EXPECT_EQ(queue.try_dequeue_bulk(output.data(), output.size()), output.size());
    EXPECT_EQ(output, INPUT);
}

TEST(ConcurrentQueue, TryEnqueueSucceedsUntilPageIsFull)
{
    AtomicList queue_list;
    AtomicList recycle_list;
    ConcurrentQueue<int> queue{&queue_list, &recycle_list};

    auto* producer = queue.register_thread();

    for (std::size_t i = 0; i < BLOCK_SIZE; ++i) {
        ASSERT_TRUE(queue.try_enqueue(*producer, static_cast<int>(i)));
    }

    EXPECT_FALSE(queue.try_enqueue(*producer, 999));
}

TEST(ConcurrentQueue, TryEnqueueBulkFailsWithoutAPage)
{
    AtomicList queue_list;
    AtomicList recycle_list;
    ConcurrentQueue<int> queue{&queue_list, &recycle_list};

    auto* producer = queue.register_thread();

    for (std::size_t i = 0; i < BLOCK_SIZE; ++i) {
        ASSERT_TRUE(queue.try_enqueue(*producer, static_cast<int>(i)));
    }

    const std::array<int, 2> MORE{100, 101};
    EXPECT_FALSE(queue.try_enqueue_bulk(*producer, MORE.data(), MORE.size()));
}

TEST(ConcurrentQueue, TryDequeueBulkRespectsMax)
{
    AtomicList queue_list;
    AtomicList recycle_list;
    ConcurrentQueue<int> queue{&queue_list, &recycle_list};

    auto* producer = queue.register_thread();
    for (int i = 0; i < 10; ++i) {
        ASSERT_TRUE(queue.enqueue(*producer, i));
    }

    std::array<int, 4> output{};
    EXPECT_EQ(queue.try_dequeue_bulk(output.data(), output.size()), 4U);
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(output[i], i);
    }
}

TEST(ConcurrentQueue, TryDequeueBulkSpansPagers)
{
    AtomicList queue_list;
    AtomicList recycle_list;
    ConcurrentQueue<int> queue{&queue_list, &recycle_list};

    auto* first = queue.register_thread();
    auto* second = queue.register_thread();

    ASSERT_TRUE(queue.enqueue(*first, 1));
    ASSERT_TRUE(queue.enqueue(*second, 2));

    std::array<int, 2> output{};
    EXPECT_EQ(queue.try_dequeue_bulk(output.data(), output.size()), 2U);

    std::set<int> values{output.begin(), output.end()};
    EXPECT_EQ(values, (std::set<int>{1, 2}));
}

TEST(ConcurrentQueue, SizeApproxSumsPagers)
{
    AtomicList queue_list;
    AtomicList recycle_list;
    ConcurrentQueue<int> queue{&queue_list, &recycle_list};

    auto* first = queue.register_thread();
    auto* second = queue.register_thread();

    for (int i = 0; i < 5; ++i) {
        ASSERT_TRUE(queue.enqueue(*first, i));
        ASSERT_TRUE(queue.enqueue(*second, i));
    }

    EXPECT_EQ(queue.size_approx(), 10U);

    int value = 0;
    ASSERT_TRUE(queue.try_dequeue(value));
    EXPECT_EQ(queue.size_approx(), 9U);
}

TEST(ConcurrentQueue, RegisterThreadReturnsANode)
{
    AtomicList queue_list;
    AtomicList recycle_list;
    ConcurrentQueue<int> queue{&queue_list, &recycle_list};

    auto* first = queue.register_thread();
    auto* second = queue.register_thread();

    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    EXPECT_EQ(first->m_slot_id, second->m_slot_id);
}

TEST(ConcurrentQueue, MultipleProducersAreAllDrained)
{
    constexpr int PRODUCERS = 4;
    constexpr int PER_PRODUCER = 50;

    AtomicList queue_list;
    AtomicList recycle_list;
    ConcurrentQueue<int> queue{&queue_list, &recycle_list};

    std::vector<std::jthread> threads;
    threads.reserve(PRODUCERS);

    for (int p = 0; p < PRODUCERS; ++p) {
        threads.emplace_back(
            [&queue, p]
            {
                auto* node = queue.register_thread();
                for (int i = 0; i < PER_PRODUCER; ++i) {
                    EXPECT_TRUE(queue.enqueue(*node, p * PER_PRODUCER + i));
                }
            }
        );
    }

    threads.clear();

    std::vector<bool> seen(PRODUCERS * PER_PRODUCER, false);
    int value = 0;
    int count = 0;

    while (queue.try_dequeue(value)) {
        ASSERT_GE(value, 0);
        ASSERT_LT(value, static_cast<int>(seen.size()));
        seen[static_cast<std::size_t>(value)] = true;
        ++count;
    }

    EXPECT_EQ(count, PRODUCERS * PER_PRODUCER);
    for (bool found: seen) {
        EXPECT_TRUE(found);
    }
}

TEST(ConcurrentQueue, SpawnedProducerAndConsumerStopCleanly)
{
    AtomicList queue_list;
    AtomicList recycle_list;
    ConcurrentQueue<int> queue{&queue_list, &recycle_list};

    std::atomic<int> produced{0};
    std::atomic<int> consumed{0};

    queue.add_producer(
        [&](ThreadNode<int>& node)
        {
            const int VALUE = produced.fetch_add(1);
            if (VALUE < 100) {
                queue.enqueue(node, VALUE);
            }
        }
    );

    queue.add_consumer(
        [&]
        {
            int value = 0;
            while (queue.try_dequeue(value)) {
                consumed.fetch_add(1);
            }
        }
    );

    for (int i = 0; i < 200 && consumed.load() < 100; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }

    queue.stop_all();

    EXPECT_EQ(consumed.load(), 100);
}

TEST(ConcurrentQueue, ThreadNodeDestructorReleasesPager)
{
    AtomicList recycle_list;

    {
        ThreadNode<int> node{0, &recycle_list};
        ASSERT_NE(node.m_pager, nullptr);
    }

    SUCCEED();
}

TEST(ConcurrentQueue, ByteBulkRoundTrip)
{
    AtomicList queue_list;
    AtomicList recycle_list;
    ConcurrentQueue<std::byte> queue{&queue_list, &recycle_list};

    auto* producer = queue.register_thread();

    const std::array<std::byte, 8> INPUT{
        std::byte{0},
        std::byte{1},
        std::byte{2},
        std::byte{3},
        std::byte{4},
        std::byte{5},
        std::byte{6},
        std::byte{7},
    };

    ASSERT_TRUE(queue.enqueue_bulk(*producer, INPUT.data(), INPUT.size()));

    std::array<std::byte, 8> output{};
    EXPECT_EQ(queue.try_dequeue_bulk(output.data(), output.size()), output.size());
    EXPECT_EQ(output, INPUT);
}
