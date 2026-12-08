#include <gtest/gtest.h>

import std;
import shared;

using namespace shared;

// Satisfies HandlerTemplate — the no-arg schedule/deschedule/release trio.
class MockScheduledHandler
{
public:
    void schedule() {}

    void deschedule() {}

    void release() {}
};

// Satisfies HandlerController — id-taking schedule/deschedule/release plus create().
class MockController
{
public:
    void schedule(std::uint32_t identifier)
    {
        m_last_scheduled = identifier;
    }

    void deschedule(std::uint32_t identifier)
    {
        m_last_descheduled = identifier;
    }

    void release(std::uint32_t identifier)
    {
        m_last_released = identifier;
    }

    MockScheduledHandler
    create(std::string_view name, WorkerFunction, ReleaseFunction, ErrorHandler)
    {
        m_created_name = name;
        return {};
    }

    std::uint32_t m_last_scheduled{0};
    std::uint32_t m_last_descheduled{0};
    std::uint32_t m_last_released{0};
    std::string m_created_name;
};

class MissingCreateController
{
public:
    void schedule(std::uint32_t) {}

    void deschedule(std::uint32_t) {}

    void release(std::uint32_t) {}
};

class MockHandler final : public HandlerBase
{
public:
    [[nodiscard]] std::string_view get_name() const noexcept override
    {
        return "mock-handler";
    }

    WorkerFunction on_execute() override
    {
        return [] {};
    }
};

class MockInstaller
{
public:
    static void install(HandlerBase&) {}
};

class MockHandlerInterface final : public HandlerInterface
{
public:
    void schedule(std::uint32_t identifier) override
    {
        m_scheduled = identifier;
    }

    void deschedule(std::uint32_t identifier) override
    {
        m_descheduled = identifier;
    }

    void release(std::uint32_t identifier) override
    {
        m_released = identifier;
    }

    std::optional<std::uint32_t> m_scheduled;
    std::optional<std::uint32_t> m_descheduled;
    std::optional<std::uint32_t> m_released;
};

TEST(HandlerConcepts, MockScheduledHandlerSatisfiesHandlerTemplate)
{
    EXPECT_TRUE(HandlerTemplate<MockScheduledHandler>);
}

TEST(HandlerConcepts, MockControllerSatisfiesHandlerController)
{
    EXPECT_TRUE(HandlerController<MockController>);
}

TEST(HandlerConcepts, ControllerMissingCreateDoesNotSatisfy)
{
    EXPECT_FALSE(HandlerController<MissingCreateController>);
}

TEST(HandlerConcepts, MockInstallerSatisfiesExecutionPattern)
{
    EXPECT_TRUE((ExecutionPattern<MockInstaller>));
}

TEST(HandlerBaseCreate, ForwardsHandlerNameIntoController)
{
    MockHandler handler;
    MockController controller;
    auto scheduled = handler.create(controller);
    EXPECT_EQ(controller.m_created_name, "mock-handler");
    scheduled.schedule();
    scheduled.deschedule();
    scheduled.release();
}

TEST(HandlerBaseCreate, DefaultHooksAreNull)
{
    MockHandler handler;
    EXPECT_FALSE(handler.on_released());
    EXPECT_FALSE(handler.on_error());
}

TEST(ThisHandler, SheduleThrowsWhenNoHandlerBound)
{
    this_handler::current = nullptr;
    EXPECT_THROW(this_handler::shedule(), std::runtime_error);
}

TEST(ThisHandler, DescheduleThrowsWhenNoHandlerBound)
{
    this_handler::current = nullptr;
    EXPECT_THROW(this_handler::deschedule(), std::runtime_error);
}

TEST(ThisHandler, ReleaseThrowsWhenNoHandlerBound)
{
    this_handler::current = nullptr;
    EXPECT_THROW(this_handler::release(), std::runtime_error);
}

TEST(ThisHandler, FreeFunctionsForwardCurrentIdToBoundHandler)
{
    MockHandlerInterface mock;
    this_handler::current = &mock;
    this_handler::current_id = 42;

    this_handler::shedule();
    ASSERT_TRUE(mock.m_scheduled.has_value());
    EXPECT_EQ(*mock.m_scheduled, 42);

    this_handler::deschedule();
    ASSERT_TRUE(mock.m_descheduled.has_value());
    EXPECT_EQ(*mock.m_descheduled, 42);

    this_handler::release();
    ASSERT_TRUE(mock.m_released.has_value());
    EXPECT_EQ(*mock.m_released, 42);

    this_handler::current = nullptr;
}
