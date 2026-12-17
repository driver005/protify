export module router:flat_route;

import std;
import :edge_kind;
import :handler;
import :middleware;

export namespace router {

/// @brief One flat child-table entry; `children_offset` is relative to its own index.
class FlatRoute
{
public:
    EdgeKind kind{EdgeKind::PATH};
    std::string segment{};
    Handler<8> handlers{};
    Middleware<192> middlewares{};
    std::size_t children_offset{0};
    std::size_t children_length{0};
};

} // namespace router
