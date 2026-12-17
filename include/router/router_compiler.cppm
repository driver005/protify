export module router:router_compiler;

import std;
import :route;
import :router_context;
import :route_handler;

export namespace router {

struct RouterCompiler
{
    /**
     * @brief Compiles `ctx` into a dispatchable handler, installing both sentinel routes.
     * @param ctx the context to build from, consumed by move.
     * @return the fully built `RouteHandler`.
     */
    [[nodiscard]] static router::RouteHandler<> build(RouterContext<>&& ctx);
};

/**
 * @brief Compiles `ctx` into a dispatchable handler.
 * @note Low-level step shared by the HTTP/2 server and the SDK route builder.
 * @param ctx the context to build from, consumed by move.
 * @return the fully built `RouteHandler`.
 */
inline router::RouteHandler<> RouterCompiler::build(RouterContext<>&& ctx)
{
    Route<> root{Route<>{"/"}.set_base_router(std::numeric_limits<std::size_t>::max())};
    Route<> fallback{Route<>{"*"}.set_base_router(std::numeric_limits<std::size_t>::max())};

    // sync the root's child count from whatever the context actually tracked, then drop
    // the root and fallback routes into their reserved slots before compiling everything
    root.update_child_routes(ctx.get_base_router_children());
    ctx[0] = root;     // FIXME(clang-tidy): unchecked operator[], consider .at()
    ctx[1] = fallback; // FIXME(clang-tidy): unchecked operator[], consider .at()
    return ctx.build();
}

} // namespace router
