#include <gtest/gtest.h>

import std;
import utils_queue_atomic_list;
import utils_queue_consts;
import utils_queue_pager;

TEST(Pager, EnqueueThenDequeue)
{
    AtomicList recycle;
    Pager<int> pager{&recycle};

    ASSERT_TRUE(pager.enqueue<AllocationMode::CAN_ALLOC>(42));

    int value = 0;
    ASSERT_TRUE(pager.dequeue<AllocationMode::CAN_ALLOC>(value));
    EXPECT_EQ(value, 42);
}

TEST(Pager, DequeueEmptyReturnsFalse)
{
    AtomicList recycle;
    Pager<int> pager{&recycle};

    int value = 0;
    EXPECT_FALSE(pager.dequeue<AllocationMode::CAN_ALLOC>(value));
}

TEST(Pager, PreservesFifoAcrossPages)
{
    AtomicList recycle;
    Pager<int> pager{&recycle};

    constexpr int COUNT = static_cast<int>(BLOCK_SIZE) * 2;

    for (int i = 0; i < COUNT; ++i) {
        ASSERT_TRUE(pager.enqueue<AllocationMode::CAN_ALLOC>(i));
    }

    for (int i = 0; i < COUNT; ++i) {
        int value = -1;
        ASSERT_TRUE(pager.dequeue<AllocationMode::CAN_ALLOC>(value));
        EXPECT_EQ(value, i);
    }

    EXPECT_EQ(pager.size(), 0U);
}

TEST(Pager, SizeTracksEnqueueAndDequeue)
{
    AtomicList recycle;
    Pager<int> pager{&recycle};

    for (int i = 0; i < 5; ++i) {
        ASSERT_TRUE(pager.enqueue<AllocationMode::CAN_ALLOC>(i));
    }

    EXPECT_EQ(pager.size(), 5U);

    int value = 0;
    ASSERT_TRUE(pager.dequeue<AllocationMode::CAN_ALLOC>(value));

    EXPECT_EQ(pager.size(), 4U);
}

TEST(Pager, CannotAllocFailsWhenNoPageIsAvailable)
{
    AtomicList recycle;
    Pager<int> pager{&recycle};

    for (std::size_t i = 0; i < BLOCK_SIZE; ++i) {
        ASSERT_TRUE(pager.enqueue<AllocationMode::CANNOT_ALLOC>(static_cast<int>(i)));
    }

    EXPECT_FALSE(pager.enqueue<AllocationMode::CANNOT_ALLOC>(999));
}

TEST(Pager, BulkEnqueueAndDequeue)
{
    AtomicList recycle;
    Pager<int> pager{&recycle};

    const std::array<int, 10> INPUT{0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    ASSERT_TRUE(pager.enqueue_bulk<AllocationMode::CAN_ALLOC>(INPUT.data(), INPUT.size()));

    std::array<int, 10> output{};
    EXPECT_EQ(
        pager.dequeue_bulk<AllocationMode::CAN_ALLOC>(output.data(), output.size()),
        output.size()
    );
    EXPECT_EQ(output, INPUT);
}
