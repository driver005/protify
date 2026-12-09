#include <gtest/gtest.h>

import std;
import utils_queue_atomic_list;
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
