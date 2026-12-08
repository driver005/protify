#include <gtest/gtest.h>

import std;
import shared;

using namespace shared;

class MockHandlerInterface final : public HandlerInterface
{
public:
    void schedule(std::uint32_t) override
    {
        ++m_schedule_count;
    }

    void deschedule(std::uint32_t) override
    {
        ++m_deschedule_count;
    }

    void release(std::uint32_t) override
    {
        ++m_release_count;
    }

    int m_schedule_count{0};
    int m_deschedule_count{0};
    int m_release_count{0};
};

TEST(TaskQueue, GetNameReturnsConstructorName)
{
    TaskQueue queue{"my-queue"};
    EXPECT_EQ(queue.get_name(), "my-queue");
}

TEST(TaskQueue, PushOnIdleQueueWakesIt)
{
    TaskQueue queue{"wake-test"};
    int wake_count = 0;
    queue.set_wake(
        [&]
        {
            ++wake_count;
        }
    );

    queue.push([] {}); // idle -> running is still false, so this wakes.
    EXPECT_EQ(wake_count, 1);
}

TEST(TaskQueue, OnExecuteRunsOldestJobAndReschedules)
{
    MockHandlerInterface mock;
    this_handler::current = &mock;
    this_handler::current_id = 7;

    TaskQueue queue{"run-test"};
    bool job_ran = false;
    queue.push(
        [&]
        {
            job_ran = true;
        }
    );

    auto worker = queue.on_execute();
    worker();

    EXPECT_TRUE(job_ran);
    EXPECT_EQ(mock.m_schedule_count, 1);

    this_handler::current = nullptr;
}

TEST(TaskQueue, OnExecuteEmptyQueueParksWithoutTouchingThisHandler)
{
    TaskQueue queue{"empty-test"};
    auto worker = queue.on_execute();
    EXPECT_NO_THROW(worker());
}

TEST(TaskQueue, ThrowingJobIsSwallowed)
{
    MockHandlerInterface mock;
    this_handler::current = &mock;
    this_handler::current_id = 1;

    TaskQueue queue{"throw-test"};
    queue.push(
        []
        {
            throw std::runtime_error{"boom"};
        }
    );

    auto worker = queue.on_execute();
    EXPECT_NO_THROW(worker());

    this_handler::current = nullptr;
}
