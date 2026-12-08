#include <gtest/gtest.h>

import std;
import io_base_engine;
import io_base_leverage;
import io_buffering;
import shared;
import interfaces;
import error;

namespace io::base::flow::flow_tests {


// Satisfies shared::HandlerController — id-taking schedule/deschedule/release plus create().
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

    Scheduled
    create(std::string_view, shared::WorkerFunction, shared::ReleaseFunction, shared::ErrorHandler)
    {
        return {};
    }
};

// Satisfies shared::FlowBase<MockFlowComponent, MockFlowController,
// leverage::Leverager<leverage::Context>> — constructible from (ReadCallback&&,
// Leverager<Context>&, Controller), has on_send(int) -> SendCallback. This is exactly the shape
// `Flow::add<T>()` requires of T.
class MockFlowComponent
{
public:
    MockFlowComponent(
        shared::ReadCallback&&,
        leverage::Leverager<leverage::Context>&,
        MockFlowController
    )
    {
    }

    shared::SendCallback on_send(int)
    {
        return [](::io::buffering::BufferNode&&) {};
    }
};

// Missing on_send() — should not satisfy FlowBase.
class NotAFlowComponent
{
public:
    NotAFlowComponent(
        shared::ReadCallback&&,
        leverage::Leverager<leverage::Context>&,
        MockFlowController
    )
    {
    }
};


TEST(Flow_concept_gating, MockFlowController_satisfies_shared_HandlerController)
{
        EXPECT_TRUE((shared::HandlerController<MockFlowController>));
    
}

TEST(Flow_concept_gating, MockFlowComponent_satisfies_the_exact_shared_FlowBase_shape_Flow_add_T_requires)
{
        EXPECT_TRUE((shared::FlowBase<
                MockFlowComponent,
                MockFlowController,
                leverage::Leverager<leverage::Context>>));
    
}

TEST(Flow_concept_gating, a_component_missing_on_send_does_not_satisfy_that_FlowBase_shape)
{
        EXPECT_TRUE((!(shared::FlowBase<
                 NotAFlowComponent,
                 MockFlowController,
                 leverage::Leverager<leverage::Context>>)));
    
}

// Flow's constructor/add()/build() are hardcoded (not template-parameterized) to
// `leverage::Leverager<leverage::Context>&` — constructing one spins up a live io_uring ring,
// the same "not unit-testable in isolation" situation `io_base_leverage`'s own test block
// documents for Leverager<Context> itself. There's no injection point here (unlike
// Receiver/Sender, which take a mockable Worker type param), so runtime
// construction/add()/build() can't be exercised without live io_uring — only the compile-time
// concept gating add<T>() relies on is covered above.

} // namespace io::base::flow::flow_tests
