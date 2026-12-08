#include <gtest/gtest.h>

import router;

// enqueue()/on_execute() need a real interfaces::io::IRequest/IResponse pair — the only concrete
// implementation lives in io::layer::http2, which needs a real socket/session, so only the
// executor's idle-state bookkeeping is covered here.

TEST(RouterExecutor, StartsIdleWithNoPendingWork)
{
    router::RouteHandler<> route_handler{};
    router::RouterExecutor executor{&route_handler};

    EXPECT_TRUE(executor.is_idle());
}

TEST(RouterExecutor, GetNameIdentifiesHandler)
{
    router::RouteHandler<> route_handler{};
    router::RouterExecutor executor{&route_handler};

    EXPECT_EQ(executor.get_name(), "router_executor");
}

TEST(RouterExecutor, SetWakeAcceptsCallbackWithoutDisturbingIdleState)
{
    router::RouteHandler<> route_handler{};
    router::RouterExecutor executor{&route_handler};

    executor.set_wake([] {});
    EXPECT_TRUE(executor.is_idle());
}
