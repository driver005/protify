#include <gtest/gtest.h>

import std;
import shared;

using namespace shared;

// Satisfies FlowLayer — constructible from (SendCallback, CloseCallback), on_read() ->
// ReadCallback.
class MockFlowLayer
{
public:
    MockFlowLayer(SendCallback, CloseCallback) {}

    ReadCallback on_read()
    {
        return [](auto&) {};
    }
};

// Missing on_read() — should not satisfy FlowLayer.
class NotAFlowLayer
{
public:
    NotAFlowLayer(SendCallback, CloseCallback) {}
};

// Satisfies HandlerController for the FlowBase concept check.
class MockFlowController
{
public:
    void schedule(std::uint32_t) {}

    void deschedule(std::uint32_t) {}

    void release(std::uint32_t) {}

    class Scheduled
    {
        public:
        void schedule() {}

        void deschedule() {}

        void release() {}
    };

    Scheduled create(std::string_view, WorkerFunction, ReleaseFunction, ErrorHandler)
    {
        return {};
    }
};

class MockLeverager
{};

// Satisfies FlowBase — constructible from (ReadCallback&&, Leverager&, Controller),
// on_send(int) -> SendCallback.
class MockFlowBase
{
public:
    MockFlowBase(ReadCallback&&, MockLeverager&, MockFlowController) {}

    SendCallback on_send(int)
    {
        return [](auto&&) {};
    }
};

TEST(FlowConcepts, MockFlowLayerSatisfiesFlowLayer)
{
    EXPECT_TRUE(FlowLayer<MockFlowLayer>);
}

TEST(FlowConcepts, TypeMissingOnReadDoesNotSatisfyFlowLayer)
{
    EXPECT_FALSE(FlowLayer<NotAFlowLayer>);
}

TEST(FlowConcepts, MockFlowBaseSatisfiesFlowBase)
{
    EXPECT_TRUE((FlowBase<MockFlowBase, MockFlowController, MockLeverager>));
}
