#include <gtest/gtest.h>

import std;
import utils_queue;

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

TEST(Pager, CircularLessThanHandlesWrap)
{
    using U32 = std::uint32_t;

    EXPECT_TRUE(circular_less_than<U32>(0, 1));
    EXPECT_FALSE(circular_less_than<U32>(1, 0));
    EXPECT_FALSE(circular_less_than<U32>(0, 0));
    EXPECT_TRUE(circular_less_than<U32>(std::numeric_limits<U32>::max(), 0));
    EXPECT_FALSE(circular_less_than<U32>(0, std::numeric_limits<U32>::max()));
}

TEST(Pager, AllocationModesAreDistinct)
{
    EXPECT_NE(
        static_cast<std::uint8_t>(AllocationMode::CAN_ALLOC),
        static_cast<std::uint8_t>(AllocationMode::CANNOT_ALLOC)
    );
}

TEST(Pager, FreshPagerHasSizeZero)
{
    AtomicList recycle;
    Pager<int> pager{&recycle};

    EXPECT_EQ(pager.size(), 0U);
}

TEST(Pager, BulkEnqueueWithZeroCountSucceeds)
{
    AtomicList recycle;
    Pager<int> pager{&recycle};

    EXPECT_TRUE(pager.enqueue_bulk<AllocationMode::CAN_ALLOC>(nullptr, 0));
    EXPECT_EQ(pager.size(), 0U);
}

TEST(Pager, BulkEnqueueSpansPages)
{
    AtomicList recycle;
    Pager<int> pager{&recycle};

    constexpr std::size_t COUNT = BLOCK_SIZE + 10;
    std::vector<int> input(COUNT);
    for (std::size_t i = 0; i < COUNT; ++i) {
        input[i] = static_cast<int>(i);
    }

    ASSERT_TRUE(pager.enqueue_bulk<AllocationMode::CAN_ALLOC>(input.data(), COUNT));

    for (std::size_t i = 0; i < COUNT; ++i) {
        int value = -1;
        ASSERT_TRUE(pager.dequeue<AllocationMode::CAN_ALLOC>(value));
        EXPECT_EQ(value, static_cast<int>(i));
    }
}

TEST(Pager, BulkEnqueueFailsMidwayWithoutAllocation)
{
    AtomicList recycle;
    Pager<int> pager{&recycle};

    for (std::size_t i = 0; i < BLOCK_SIZE; ++i) {
        ASSERT_TRUE(pager.enqueue<AllocationMode::CANNOT_ALLOC>(static_cast<int>(i)));
    }

    const std::array<int, 2> MORE{100, 101};
    EXPECT_FALSE(pager.enqueue_bulk<AllocationMode::CANNOT_ALLOC>(MORE.data(), MORE.size()));
    EXPECT_EQ(pager.size(), BLOCK_SIZE);
}

TEST(Pager, DequeueBulkOnEmptyReturnsZero)
{
    AtomicList recycle;
    Pager<int> pager{&recycle};

    std::array<int, 4> output{};
    EXPECT_EQ(pager.dequeue_bulk<AllocationMode::CAN_ALLOC>(output.data(), output.size()), 0U);
}

TEST(Pager, DequeueBulkRespectsMax)
{
    AtomicList recycle;
    Pager<int> pager{&recycle};

    for (int i = 0; i < 10; ++i) {
        ASSERT_TRUE(pager.enqueue<AllocationMode::CAN_ALLOC>(i));
    }

    std::array<int, 4> output{};
    EXPECT_EQ(pager.dequeue_bulk<AllocationMode::CAN_ALLOC>(output.data(), output.size()), 4U);

    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(output[i], i);
    }
    EXPECT_EQ(pager.size(), 6U);
}

TEST(Pager, DequeueBulkSpansPages)
{
    AtomicList recycle;
    Pager<int> pager{&recycle};

    constexpr std::size_t COUNT = BLOCK_SIZE * 2;
    std::vector<int> input(COUNT);
    for (std::size_t i = 0; i < COUNT; ++i) {
        input[i] = static_cast<int>(i);
    }

    ASSERT_TRUE(pager.enqueue_bulk<AllocationMode::CAN_ALLOC>(input.data(), COUNT));

    std::vector<int> output(COUNT);
    EXPECT_EQ(pager.dequeue_bulk<AllocationMode::CAN_ALLOC>(output.data(), output.size()), COUNT);
    EXPECT_EQ(output, input);
}

TEST(Pager, PartialBulkThenRemainder)
{
    AtomicList recycle;
    Pager<int> pager{&recycle};

    for (int i = 0; i < 30; ++i) {
        ASSERT_TRUE(pager.enqueue<AllocationMode::CAN_ALLOC>(i));
    }

    std::array<int, 10> first{};
    std::array<int, 20> second{};

    EXPECT_EQ(pager.dequeue_bulk<AllocationMode::CAN_ALLOC>(first.data(), first.size()), 10U);
    EXPECT_EQ(pager.dequeue_bulk<AllocationMode::CAN_ALLOC>(second.data(), second.size()), 20U);

    for (int i = 0; i < 10; ++i) {
        EXPECT_EQ(first[i], i);
    }
    for (int i = 0; i < 20; ++i) {
        EXPECT_EQ(second[i], i + 10);
    }
}

TEST(Pager, RecyclesPagesBetweenInstances)
{
    AtomicList recycle;

    {
        Pager<int> first{&recycle};

        for (std::size_t i = 0; i < BLOCK_SIZE; ++i) {
            ASSERT_TRUE(first.enqueue<AllocationMode::CAN_ALLOC>(static_cast<int>(i)));
        }
        for (std::size_t i = 0; i < BLOCK_SIZE; ++i) {
            int value = -1;
            ASSERT_TRUE(first.dequeue<AllocationMode::CAN_ALLOC>(value));
        }
    }

    Pager<int> second{&recycle};

    for (std::size_t i = 0; i < BLOCK_SIZE; ++i) {
        ASSERT_TRUE(second.enqueue<AllocationMode::CANNOT_ALLOC>(static_cast<int>(i)));
    }

    EXPECT_FALSE(second.enqueue<AllocationMode::CANNOT_ALLOC>(999));
}

namespace {

struct Tracked
{
    static inline std::atomic<int> live{0};

    Tracked()
    {
        ++live;
    }

    explicit Tracked(int value) :
        value{value}
    {
        ++live;
    }

    Tracked(const Tracked& other) :
        value{other.value}
    {
        ++live;
    }

    Tracked(Tracked&& other) noexcept :
        value{other.value}
    {
        ++live;
    }

    Tracked& operator=(const Tracked&) = default;
    Tracked& operator=(Tracked&&) = default;

    ~Tracked()
    {
        --live;
    }

    int value{0};
};

} // namespace

TEST(Pager, DestructorDestroysLiveElements)
{
    ASSERT_EQ(Tracked::live.load(), 0);

    {
        AtomicList recycle;
        Pager<Tracked> pager{&recycle};

        for (int i = 0; i < 10; ++i) {
            ASSERT_TRUE(pager.enqueue<AllocationMode::CAN_ALLOC>(Tracked{i}));
        }

        EXPECT_GT(Tracked::live.load(), 0);
    }

    EXPECT_EQ(Tracked::live.load(), 0);
}
