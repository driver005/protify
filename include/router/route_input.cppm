export module router:route_input;

import std;
import :handler;
import :middleware;

export namespace router {

/// @brief One registration to insert; its handlers are borrowed and only read during build.
class RouteInput
{
public:
    std::string_view segment{};
    std::size_t parent_router{0};
    std::size_t router_number{0};
    const Handler<8>* handlers{nullptr};
    const Middleware<192>* middlewares{nullptr};
};

} // namespace router
