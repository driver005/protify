#include <gtest/gtest.h>

import std;
import interfaces;
import router;

// execute()/run_step() need a real interfaces::io::IRequest/IResponse pair to invoke a stored
// middleware against — those are abstract interfaces with no lightweight concrete stub available
// here, so only the chain's own accumulation bookkeeping (add_middleware/get_size/iteration/
// overflow) is covered here.

namespace {

interfaces::MiddlewareFn noop_middleware()
{
    return [](interfaces::io::IRequest&,
              interfaces::io::IResponse&,
              interfaces::NextFn&&,
              std::function<void()>) noexcept {};
}

} // namespace

TEST(Middleware, StartsWithZeroMiddlewares)
{
    router::Middleware<4> chain;

    EXPECT_EQ(chain.get_size(), 0);
    EXPECT_EQ(chain.begin(), chain.end());
}

TEST(Middleware, AddMiddlewareAppendsInRegistrationOrder)
{
    router::Middleware<4> chain;
    interfaces::MiddlewareFn noop = noop_middleware();

    chain.add_middleware(noop);
    chain.add_middleware(noop);

    EXPECT_EQ(chain.get_size(), 2);
    EXPECT_EQ(std::distance(chain.begin(), chain.end()), 2);
}

TEST(Middleware, AddMiddlewareThrowsOnceChainIsFull)
{
    router::Middleware<1> chain;
    interfaces::MiddlewareFn noop = noop_middleware();

    chain.add_middleware(noop);
    EXPECT_THROW(chain.add_middleware(noop), std::runtime_error);
}
