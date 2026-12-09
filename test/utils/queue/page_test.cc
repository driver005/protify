#include <gtest/gtest.h>

import std;
import utils_queue;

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

TEST(Page, StartsNotEmpty)
{
    Page<int> page;
    EXPECT_FALSE(page.is_empty());
}

TEST(Page, SetEmptyReportsTrueOnTheLastSlot)
{
    Page<int> page;

    for (std::size_t i = 0; i + 1 < BLOCK_SIZE; ++i) {
        EXPECT_FALSE(page.set_empty());
    }

    EXPECT_TRUE(page.set_empty());
    EXPECT_TRUE(page.is_empty());
}

TEST(Page, SetManyEmptyHandlesZeroAndFull)
{
    Page<int> page;

    EXPECT_FALSE(page.set_many_empty(0));
    EXPECT_FALSE(page.is_empty());

    EXPECT_TRUE(page.set_many_empty(BLOCK_SIZE));
    EXPECT_TRUE(page.is_empty());
}

TEST(Page, SetFullEmptyMarksThePageEmpty)
{
    Page<int> page;

    page.set_full_empty();

    EXPECT_TRUE(page.is_empty());
}

TEST(Page, ResetEmptyMakesThePageReusable)
{
    Page<int> page;

    page.set_full_empty();
    page.reset_empty();

    EXPECT_FALSE(page.is_empty());
}

TEST(Page, IndexWrapsAtBlockSize)
{
    Page<int> page;

    EXPECT_EQ(page[0], page[BLOCK_SIZE]);
    EXPECT_EQ(page[3], page[BLOCK_SIZE + 3]);
}

TEST(Page, ConstIndexReturnsTheSameSlot)
{
    Page<int> page;
    const Page<int>& const_page = page;

    EXPECT_EQ(const_page[0], const_page[BLOCK_SIZE]);
    EXPECT_EQ(const_page[7], const_page[BLOCK_SIZE + 7]);
}

TEST(Page, NextLinkStartsNull)
{
    Page<int> page;
    EXPECT_EQ(page.m_next.load(), nullptr);
}

TEST(Page, DestructorDestroysEveryElement)
{
    ASSERT_EQ(Tracked::live.load(), 0);

    {
        Page<Tracked> page;
        EXPECT_EQ(Tracked::live.load(), static_cast<int>(BLOCK_SIZE));
    }

    EXPECT_EQ(Tracked::live.load(), 0);
}
