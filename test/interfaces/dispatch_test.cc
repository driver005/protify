#include <gtest/gtest.h>

import std;
import interfaces;

using namespace interfaces::io;

TEST(DispatchResult, DefaultAndReadyAreImmediatelyReady)
{
    DispatchResult default_result;
    auto ready_result = DispatchResult::ready();

    EXPECT_TRUE(default_result.is_ready());
    EXPECT_TRUE(ready_result.is_ready());
}

TEST(DispatchResult, PendingIsNotReadyUntilSubscribed)
{
    auto result = DispatchResult::pending([](ResponseCompleter) {});

    EXPECT_FALSE(result.is_ready());
}

TEST(DispatchResult, SubscribeInvokesOnReadySynchronously)
{
    bool on_ready_called = false;
    auto result = DispatchResult::pending(
        [&on_ready_called](ResponseCompleter completer)
        {
            on_ready_called = true;
            EXPECT_TRUE(static_cast<bool>(completer));
        }
    );

    std::move(result).subscribe([](ResponseWriter) {});

    EXPECT_TRUE(on_ready_called);
}

TEST(DispatchResult, SubscribeOnReadyResultIsNoOp)
{
    bool completer_called = false;
    auto result = DispatchResult::ready();

    std::move(result).subscribe(
        [&completer_called](ResponseWriter)
        {
            completer_called = true;
        }
    );

    EXPECT_FALSE(completer_called);
}

TEST(DispatchFunction, DefaultAndNullAreBothEmpty)
{
    DispatchFunction default_fn;
    DispatchFunction null_fn{nullptr};

    EXPECT_FALSE(static_cast<bool>(default_fn));
    EXPECT_FALSE(static_cast<bool>(null_fn));
}

TEST(DispatchFunction, VoidHandlerAlwaysReportsReady)
{
    bool called = false;
    DispatchFunction dispatch{[&called](IRequest&, IResponse&)
                              {
                                  called = true;
                              }};
    IRequest req;
    IResponse res;

    EXPECT_TRUE(static_cast<bool>(dispatch));
    auto result = dispatch(req, res);

    EXPECT_TRUE(called);
    EXPECT_TRUE(result.is_ready());
}

TEST(DispatchFunction, DispatchResultHandlerPassesResultThrough)
{
    DispatchFunction dispatch{[](IRequest&, IResponse&)
                              {
                                  return DispatchResult::pending([](ResponseCompleter) {});
                              }};
    IRequest req;
    IResponse res;

    auto result = dispatch(req, res);

    EXPECT_FALSE(result.is_ready());
}
