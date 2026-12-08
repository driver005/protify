#include <gtest/gtest.h>

import std;
import interfaces;
import router;

namespace {

interfaces::HandlerFn noop_handler()
{
    return [](interfaces::io::IRequest&, interfaces::io::IResponse&, std::function<void()>) {};
}

} // namespace

TEST(Handler, StartsEmptyAndFindReturnsNullptr)
{
    router::Handler<4> table;

    EXPECT_EQ(table.get_size(), 0);
    EXPECT_EQ(table.find(interfaces::io::types::Method::GET), nullptr);
}

TEST(Handler, AddHandlerRegistersByMethodAndFindRetrievesIt)
{
    router::Handler<4> table;
    table.add_handler(interfaces::io::types::Method::GET, noop_handler());

    EXPECT_EQ(table.get_size(), 1);
    EXPECT_NE(table.find(interfaces::io::types::Method::GET), nullptr);
    EXPECT_EQ(table.find(interfaces::io::types::Method::POST), nullptr);
}

TEST(Handler, RegisteringSameMethodTwiceThrows)
{
    router::Handler<4> table;
    table.add_handler(interfaces::io::types::Method::GET, noop_handler());

    EXPECT_THROW(
        table.add_handler(interfaces::io::types::Method::GET, noop_handler()),
        std::runtime_error
    );
}

TEST(Handler, AddHandlerThrowsOnceTableIsFull)
{
    router::Handler<1> table;
    table.add_handler(interfaces::io::types::Method::GET, noop_handler());

    EXPECT_THROW(
        table.add_handler(interfaces::io::types::Method::POST, noop_handler()),
        std::runtime_error
    );
}

TEST(HandlerPool, StartsEmpty)
{
    router::HandlerPool<4> pool;

    EXPECT_EQ(pool.get_size(), 0);
    EXPECT_EQ(pool.begin(), pool.end());
}

TEST(HandlerPool, AddHandlerAppendsAndFindResolvesViaIndexPlusMaskOffset)
{
    router::HandlerPool<4> pool;
    pool.add_handler(noop_handler());
    pool.add_handler(noop_handler());

    router::Handler<4> table;
    table.add_handler(interfaces::io::types::Method::GET, noop_handler());

    // Handler's own mask encodes GET at offset 0 into ITS table; reusing that mask against
    // the pool with idx=1 should resolve to slot 1 (idx + offset).
    EXPECT_NE(
        pool.find(1, table.get_mask(), interfaces::io::types::Method::GET),
        nullptr
    );
    EXPECT_EQ(
        pool.find(1, table.get_mask(), interfaces::io::types::Method::POST),
        nullptr
    );
}

TEST(HandlerPool, AddHandlerThrowsOncePoolIsFull)
{
    router::HandlerPool<1> pool;
    pool.add_handler(noop_handler());

    EXPECT_THROW(pool.add_handler(noop_handler()), std::runtime_error);
}
