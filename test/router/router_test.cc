#include <gtest/gtest.h>

import std;
import interfaces;
import telemetry;
import router;

// RouteHandler::match() needs a live interfaces::io::IRequest/IResponse pair (the only concrete
// implementation lives in io::layer::http2, which needs a real socket/session) — only RouterNode's
// own segment-matching logic and RouteHandler's non-dispatch bookkeeping are covered here.

namespace {

interfaces::MiddlewareFn noop_middleware()
{
    return [](interfaces::io::IRequest&,
              interfaces::io::IResponse&,
              interfaces::NextFn&&,
              std::function<void()>) noexcept {};
}

} // namespace

TEST(RouterNode, DefaultConstructedNodeHasNoChildrenAndPathKind)
{
    router::RouterNode node;

    EXPECT_EQ(node.get_kind(), router::EdgeKind::PATH);
    EXPECT_EQ(node.get_children_length(), 0U);
}

TEST(RouterNode, PopulatedConstructorStoresEveryField)
{
    router::RouterNode node{
        router::EdgeKind::PARAM, "id", 3, 2, 1, 4, 5, router::HandlerMask{0xFF'FF}
    };

    EXPECT_EQ(node.get_kind(), router::EdgeKind::PARAM);
    EXPECT_EQ(node.get_literal(), "id");
    EXPECT_EQ(node.get_data_offset(), 3);
    EXPECT_EQ(node.get_children_length(), 2U);
    EXPECT_EQ(node.get_middleware_offset(), 1);
    EXPECT_EQ(node.get_middleware_length(), 4);
    EXPECT_EQ(node.get_handler_offset(), 5);
    EXPECT_EQ(node.get_handler_mask()[0], 0xFF'FF);
}

TEST(RouterNode, FindChildReturnsNulloptWhenNodeHasNoChildren)
{
    router::RouterNode node{
        router::EdgeKind::PATH, "root", 0, 0, 0, 0, 0, router::HANDLER_MASK
    };
    std::array<router::RouterNode, 1> table{};
    std::size_t index = 0;

    EXPECT_FALSE(node.find_child("anything", table, index).has_value());
}

TEST(RouterNode, FindChildSingleChildExactLiteralMatchSucceedsAndMismatchFails)
{
    std::array<router::RouterNode, 1> table{
        router::RouterNode{
            router::EdgeKind::PATH, "users", 0, 0, 0, 0, 0, router::HANDLER_MASK
        }
    };
    router::RouterNode parent{
        router::EdgeKind::PATH, "root", 0, 1, 0, 0, 0, router::HANDLER_MASK
    };

    std::size_t index = 0;
    auto matched = parent.find_child("users", table, index);
    ASSERT_TRUE(matched.has_value());
    EXPECT_EQ(matched->get_literal(), "users");

    index = 0;
    EXPECT_FALSE(parent.find_child("other", table, index).has_value());
}

TEST(RouterNode, FindChildSingleChildParamChildMatchesAnySegment)
{
    std::array<router::RouterNode, 1> table{
        router::RouterNode{router::EdgeKind::PARAM, "", 0, 0, 0, 0, 0, router::HANDLER_MASK}
    };
    router::RouterNode parent{
        router::EdgeKind::PATH, "root", 0, 1, 0, 0, 0, router::HANDLER_MASK
    };

    std::size_t index = 0;
    auto matched = parent.find_child("42", table, index);
    ASSERT_TRUE(matched.has_value());
    EXPECT_EQ(matched->get_kind(), router::EdgeKind::PARAM);
}

TEST(RouterNode, FindChildSingleChildWildcardMatchesAsFallback)
{
    std::array<router::RouterNode, 1> table{
        router::RouterNode{router::EdgeKind::WILD, "", 0, 0, 0, 0, 0, router::HANDLER_MASK}
    };
    router::RouterNode parent{
        router::EdgeKind::PATH, "root", 0, 1, 0, 0, 0, router::HANDLER_MASK
    };

    std::size_t index = 0;
    auto matched = parent.find_child("whatever", table, index);
    ASSERT_TRUE(matched.has_value());
    EXPECT_EQ(matched->get_kind(), router::EdgeKind::WILD);
}

TEST(RouterNode, FindChildMultipleChildrenExactLiteralWinsOverSiblingWildcard)
{
    std::array<router::RouterNode, 2> table{
        router::RouterNode{
            router::EdgeKind::PATH, "users", 0, 0, 0, 0, 0, router::HANDLER_MASK
        },
        router::RouterNode{router::EdgeKind::WILD, "", 0, 0, 0, 0, 0, router::HANDLER_MASK},
    };
    router::RouterNode parent{
        router::EdgeKind::PATH, "root", 0, 2, 0, 0, 0, router::HANDLER_MASK
    };

    std::size_t index = 0;
    auto matched = parent.find_child("users", table, index);
    ASSERT_TRUE(matched.has_value());
    EXPECT_EQ(matched->get_kind(), router::EdgeKind::PATH);
    EXPECT_EQ(matched->get_literal(), "users");
}

TEST(RouterNode, FindChildMultipleChildrenNoLiteralMatchFallsBackToWildcard)
{
    std::array<router::RouterNode, 2> table{
        router::RouterNode{
            router::EdgeKind::PATH, "users", 0, 0, 0, 0, 0, router::HANDLER_MASK
        },
        router::RouterNode{router::EdgeKind::WILD, "", 0, 0, 0, 0, 0, router::HANDLER_MASK},
    };
    router::RouterNode parent{
        router::EdgeKind::PATH, "root", 0, 2, 0, 0, 0, router::HANDLER_MASK
    };

    std::size_t index = 0;
    auto matched = parent.find_child("nope", table, index);
    ASSERT_TRUE(matched.has_value());
    EXPECT_EQ(matched->get_kind(), router::EdgeKind::WILD);
}

TEST(RouteHandler, AddRouteStoresNodeWithoutThrowing)
{
    telemetry::Telemetry telemetry;
    router::RouteHandler<> handler{telemetry};

    EXPECT_NO_THROW(handler.add_route(
        router::EdgeKind::PATH,
        "foo",
        0,
        router::Handler<8>{},
        router::Middleware<192>{},
        0
    ));
}

TEST(RouteHandler, AddGlobalMiddlewareDoesNotThrow)
{
    telemetry::Telemetry telemetry;
    router::RouteHandler<> handler{telemetry};

    EXPECT_NO_THROW(handler.add_global_middleware(noop_middleware()));
}
