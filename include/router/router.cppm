export module router:router;

import std;
import interfaces;
import :route;
import :route_path;
import :router_context;

export namespace router {

template<std::size_t MaxMiddlewareSize = 192>
class Router
{
public:
    // constexpr Router() : m_ctx{}, m_router_number{0}, m_router_index{0} {}

private:
    /**
     * @brief Registers a scope path as a chain of nested router nodes.
     * @param path bare segments, possibly `/`-separated.
     * @param router_number the number kept by the deepest node.
     * @param chain appended with every node index, root segment first.
     * @return the index of the deepest node.
     */
    std::size_t register_path(
        std::string_view path,
        std::size_t router_number,
        std::vector<std::size_t>& chain
    )
    {
        auto& ctx = m_ctx.get();
        const RoutePath route_path{path};
        std::vector<std::string_view> segments;
        for (const auto part: route_path.split()) {
            segments.push_back(part);
        }
        if (segments.empty()) {
            const auto idx = ctx.add_route(Route<>{""}.set_router_number(router_number));
            chain.push_back(idx);
            return idx;
        }
        std::size_t prev_index = std::numeric_limits<std::size_t>::max();
        std::size_t prev_router = 0;
        for (std::size_t i = 0; i < segments.size(); ++i) {
            const bool is_root = (i == 0);
            const bool is_last = (i + 1 == segments.size());
            const std::size_t own_number =
                is_last ? router_number : ctx.get_highest_router_number();
            const std::size_t base = is_root ? std::size_t{0} : prev_router;

            Route<> node = Route<>{segments[i]}.set_router_number(own_number);
            if (!is_root) {
                node.update_base_router(base);
            }
            const std::size_t idx = ctx.add_route(std::move(node));
            if (!is_root) {
                ctx[prev_index].increment_child_routes();
            }
            chain.push_back(idx);
            prev_index = idx;
            prev_router = own_number;
        }
        return prev_index;
    }

public:
    /**
     * @brief Registers this router's path under `ctx` and claims a fresh router number.
     * @param ctx the shared context this router lives in; must outlive the router.
     * @param path the router's own path segment.
     */
    constexpr Router(RouterContext<>& ctx, std::string_view path) :
        m_ctx{ctx},
        m_router_number{ctx.get_highest_router_number()},
        m_router_index{0}
    {
        // m_chain is declared after m_router_index, so it isn't constructed yet when the
        // member-init list runs — fill a local first, then move it in.
        std::vector<std::size_t> chain;
        m_router_index = register_path(path, m_router_number, chain);
        m_chain = std::move(chain);
    }

    /**
     * @brief Registers this router's path under `ctx` with `middlewares` attached up front.
     * @tparam Args pack of callables convertible to `interfaces::MiddlewareFn`.
     * @param ctx the shared context this router lives in; must outlive the router.
     * @param path the router's own path segment.
     * @param middlewares middleware functions to attach, in order.
     */
    template<typename... Args>
        requires(std::is_convertible_v<Args, interfaces::MiddlewareFn> && ...)
    constexpr Router(RouterContext<>& ctx, std::string_view path, Args&&... middlewares) :
        m_ctx{ctx},
        m_router_number{ctx.get_highest_router_number()},
        m_router_index{ctx.add_route(
            Route<>{path, std::forward<Args>(middlewares)...}.set_router_number(m_router_number)
        )}
    {
        m_chain.push_back(m_router_index);
    }

    /**
     * @brief Builder-style: appends a middleware to this router's own route.
     * @param middleware the middleware function to append.
     * @note Rvalue-qualified (`&&`).
     * @return `*this`, moved out.
     */
    constexpr Router<> use(interfaces::MiddlewareFn middleware) &&
    {
        m_ctx.get()[m_router_index].add_middleware(
            middleware
        ); // FIXME(clang-tidy): unchecked operator[], consider .at()
        return std::move(*this);
    }

    /**
     * @brief Builder-style: registers `handler` for `GET` on this router's own route.
     * @param handler the handler function to run for `GET` requests.
     * @note Rvalue-qualified (`&&`).
     * @throws std::runtime_error if a `GET` handler is already registered.
     * @return `*this`, moved out.
     */
    Router<> get(interfaces::HandlerFn handler) &&
    {
        m_ctx.get()[m_router_index].add_handler_in_place(
            interfaces::io::types::Method::GET, // FIXME(clang-tidy): unchecked operator[], consider
                                                // .at()
            std::move(handler)
        );
        return std::move(*this);
    }

    /**
     * @brief Builder-style: registers `handler` for `POST` on this router's own route.
     * @param handler the handler function to run for `POST` requests.
     * @note Rvalue-qualified (`&&`).
     * @throws std::runtime_error if a `POST` handler is already registered.
     * @return `*this`, moved out.
     */
    Router<> post(interfaces::HandlerFn handler) &&
    {
        m_ctx.get()[m_router_index].add_handler_in_place(
            interfaces::io::types::Method::POST, // FIXME(clang-tidy): unchecked operator[],
                                                 // consider .at()
            std::move(handler)
        );
        return std::move(*this);
    }

    /**
     * @brief Builder-style: registers `handler` for `PUT` on this router's own route.
     * @param handler the handler function to run for `PUT` requests.
     * @note Rvalue-qualified (`&&`).
     * @throws std::runtime_error if a `PUT` handler is already registered.
     * @return `*this`, moved out.
     */
    Router<> put(interfaces::HandlerFn handler) &&
    {
        m_ctx.get()[m_router_index].add_handler_in_place(
            interfaces::io::types::Method::PUT, // FIXME(clang-tidy): unchecked operator[], consider
                                                // .at()
            std::move(handler)
        );
        return std::move(*this);
    }

    /**
     * @brief Builder-style: registers `handler` for `DELETE` on this router's own route.
     * @param handler the handler function to run for `DELETE` requests.
     * @note Rvalue-qualified (`&&`).
     * @throws std::runtime_error if a `DELETE` handler is already registered.
     * @return `*this`, moved out.
     */
    Router<> delt(interfaces::HandlerFn handler) &&
    {
        m_ctx.get()[m_router_index].add_handler_in_place(
            interfaces::io::types::Method::DELETE, // FIXME(clang-tidy): unchecked operator[],
                                                   // consider .at()
            std::move(handler)
        );
        return std::move(*this);
    }

    /**
     * @brief Builder-style: registers `handler` for `PATCH` on this router's own route.
     * @param handler the handler function to run for `PATCH` requests.
     * @note Rvalue-qualified (`&&`).
     * @throws std::runtime_error if a `PATCH` handler is already registered.
     * @return `*this`, moved out.
     */
    Router<> patch(interfaces::HandlerFn handler) &&
    {
        m_ctx.get()[m_router_index].add_handler_in_place(
            interfaces::io::types::Method::PATCH, // FIXME(clang-tidy): unchecked operator[],
                                                  // consider .at()
            std::move(handler)
        );
        return std::move(*this);
    }

    /**
     * @brief Nests `sub` under this router and reparents every segment of its chain.
     * @param sub the sub-router to nest; it must share this router's context.
     * @note Sharing the context matters, or the chain indices hit the wrong table.
     * @return `*this`, moved out.
     */
    constexpr Router<> add_router(Router<> sub) &&
    {
        // Reparent *every* segment of a multi-segment sub-router, preserving the chain:
        // the first segment hangs off this router, each following one off its predecessor.
        // Reparenting only the deepest node (the old behaviour) split the chain in two and
        // left an orphan at the root whose child offset pointed into the wrong table row.
        for (std::size_t i = 0; i < sub.m_chain.size(); ++i) {
            const auto parent_number =
                i == 0 ? m_router_number : m_ctx.get()[sub.m_chain[i - 1]].get_router_number();
            m_ctx.get()[sub.m_chain[i]].update_base_router(parent_number);
        }
        // Only the first segment was ever counted as a base-router child — undo that once,
        // then bump this router's own child count to reflect the new nesting.
        m_ctx.get().decrement_base_router_children();
        m_ctx.get()[m_router_index]
            .increment_child_routes(); // FIXME(clang-tidy): unchecked operator[], consider .at()
        return std::move(*this);
    }

    /**
     * @brief Adds a standalone `Route` as a child of this router.
     * @param sub the route, reparented to this router before being stored.
     * @return `*this`, moved out.
     */
    constexpr Router<> add_route(Route<> sub) &&
    {
        // tag the new route as belonging to this router, then push it into the shared context
        sub.update_base_router(m_router_number);
        m_ctx.get().add_route(std::move(sub));
        // and record the extra child on this router's own route entry
        m_ctx.get()[m_router_index]
            .increment_child_routes(); // FIXME(clang-tidy): unchecked operator[], consider .at()
        return std::move(*this);
    }

    /**
     * @brief Gets this router's own router number.
     * @return the router number.
     */
    [[nodiscard]] constexpr std::size_t get_router_number() const noexcept
    {
        return m_router_number;
    }

    /**
     * @brief Gets the index of this router's underlying route in the shared context.
     * @return the route index.
     */
    [[nodiscard]] constexpr std::size_t get_router_index() const noexcept
    {
        return m_router_index;
    }

private:
    std::reference_wrapper<RouterContext<>> m_ctx;
    std::size_t m_router_number;
    std::size_t m_router_index;
    /// @brief Indices of every segment of this router's path chain, root segment first.
    std::vector<std::size_t> m_chain{};
};

} // namespace router
