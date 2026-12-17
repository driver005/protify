export module router:route;

import std;
import interfaces;
import :handler;
import :middleware;

export namespace router {

template<std::size_t MaxHandlerSize = 8, std::size_t MaxMiddlewareSize = 192>
class Route
{
public:
    /** @brief Default-constructs a blank, unbuilt route. */
    constexpr Route() :
        m_is_build{false},
        m_router_number{0},
        m_base_router{0},
        m_child_routes{0},
        m_handler{},
        m_local_middleware{}
    {
    }

    /**
     * @brief Constructs a leaf route for a single path segment.
     * @param path the segment; `""` or `"/"` is the scope root and `"*"` is the wildcard.
     * @note A leading `/` is stripped; multi-segment paths must be nested sub-routers.
     * @throws std::runtime_error if `path` is neither `"*"` nor a single segment.
     */
    constexpr Route<>(std::string_view path) :
        m_path{path.size() > 1 && path.starts_with('/') ? path.substr(1) : path},
        m_is_build{false},
        m_router_number{0},
        m_base_router{0},
        m_child_routes{0},
        m_handler{},
        m_local_middleware{}
    {
        // A lone "/" is the scope-root resource — treat it the same as "".
        if (path == "/") {
            m_path.clear();
        }
        if (path != "*" && m_path.find('/') != std::string::npos) {
            throw std::runtime_error(
                std::format("Leaf route path must be a single segment: '{}'", path)
            );
        }
    }

    /**
     * @brief Constructs a leaf route and attaches `middlewares` in order.
     * @tparam Args pack of callables convertible to `interfaces::MiddlewareFn`.
     * @param path the route path, validated like the single-argument constructor.
     * @param middlewares middleware functions, added and later run in the order given.
     * @throws std::runtime_error if `path` is neither `"*"` nor a single segment.
     */
    template<typename... Args>
        requires(std::is_convertible_v<Args, interfaces::MiddlewareFn> && ...)
    constexpr Route(std::string_view path, Args&&... middlewares) :
        m_path{path.size() > 1 && path.starts_with('/') ? path.substr(1) : path},
        m_is_build{false},
        m_router_number{0},
        m_base_router{0},
        m_child_routes{0},
        m_handler{}
    {
        // leaf routes are single segments; ws::resource("") and "*" are valid.
        // A lone "/" is the scope-root resource — treat it the same as "".
        if (path == "/") {
            m_path.clear();
        }
        if (path != "*" && m_path.find('/') != std::string::npos) {
            throw std::runtime_error(
                std::format("Leaf route path must be a single segment: '{}'", path)
            );
        }
        // register each middleware in the pack, in the order they were passed — that order
        // becomes execution order at match time
        (m_local_middleware.add_middleware(std::forward<Args>(middlewares)), ...);
    }

    /**
     * @brief Appends one middleware to this route's local chain, builder-style.
     * @param middleware the middleware function to append.
     * @note Rvalue-qualified — chain off a temporary, not a named lvalue.
     * @return `*this`, moved out, ready for the next chained call.
     */
    constexpr Route<> use(interfaces::MiddlewareFn middleware) &&
    {
        m_local_middleware.add_middleware(std::move(middleware));
        return std::move(*this);
    }

    /**
     * @brief Builder-style: registers `handler` for `GET` on this route.
     * @param handler the handler function to run for `GET` requests.
     * @return `*this`, moved out.
     */
    Route<> get(interfaces::HandlerFn handler)
    {
        return add_handler(interfaces::io::types::Method::GET, std::move(handler));
    }

    /**
     * @brief Builder-style: registers `handler` for `POST` on this route.
     * @param handler the handler function to run for `POST` requests.
     * @return `*this`, moved out.
     */
    Route<> post(interfaces::HandlerFn handler)
    {
        return add_handler(interfaces::io::types::Method::POST, std::move(handler));
    }

    /**
     * @brief Builder-style: registers `handler` for `PUT` on this route.
     * @param handler the handler function to run for `PUT` requests.
     * @return `*this`, moved out.
     */
    Route<> put(interfaces::HandlerFn handler)
    {
        return add_handler(interfaces::io::types::Method::PUT, std::move(handler));
    }

    /**
     * @brief Builder-style: registers `handler` for `PATCH` on this route.
     * @param handler the handler function to run for `PATCH` requests.
     * @return `*this`, moved out.
     */
    constexpr Route<> patch(interfaces::HandlerFn handler)
    {
        return add_handler(interfaces::io::types::Method::PATCH, std::move(handler));
    }

    /**
     * @brief Builder-style: registers `handler` for `DELETE` on this route.
     * @param handler the handler function to run for `DELETE` requests.
     * @note Named `delt` because `delete` is a keyword.
     * @return `*this`, moved out.
     */
    constexpr Route<> delt(interfaces::HandlerFn handler)
    {
        return add_handler(interfaces::io::types::Method::DELETE, std::move(handler));
    }

    /**
     * @brief Builder-style: registers `handler` for `HEAD` on this route.
     * @param handler the handler function to run for `HEAD` requests.
     * @return `*this`, moved out.
     */
    constexpr Route<> head(interfaces::HandlerFn handler)
    {
        return add_handler(interfaces::io::types::Method::HEAD, std::move(handler));
    }

    /**
     * @brief Builder-style: registers `handler` for `OPTIONS` on this route.
     * @param handler the handler function to run for `OPTIONS` requests.
     * @return `*this`, moved out.
     */
    constexpr Route<> options(interfaces::HandlerFn handler)
    {
        return add_handler(interfaces::io::types::Method::OPTIONS, std::move(handler));
    }

    /**
     * @brief Registers `handler` for `method`; the shared path behind the verb helpers.
     * @param method the HTTP method to bind.
     * @param handler the handler to run when `method` matches.
     * @warning At compile time a duplicate is ignored — the `static_assert` is commented out.
     * @throws std::runtime_error at runtime if a handler for `method` already exists.
     * @return `*this`, moved out.
     */
    constexpr Route<>
    add_handler(interfaces::io::types::Method method, interfaces::HandlerFn handler)
    {
        // no existing handler for this method — register it and we're done
        auto handler_fnc = m_handler.find(method);
        if (!handler_fnc) {
            m_handler.add_handler(method, std::move(handler));
            return std::move(*this);
        }


        // duplicate handler found — compile-time and runtime disagree on what happens here.
        // at compile time the static_assert that should catch this is commented out, so it
        // just quietly returns unchanged; only the runtime path actually throws
        if consteval {
            // static_assert(false, "Duplicate handler found for method please check your routes");
            return std::move(*this);
        } else {
            throw std::runtime_error(
                std::format(
                    "Handler for method {} already exists on path {}",
                    std::to_underlying(method),
                    m_path
                )
            );
        }
    }

    /**
     * @brief Registers `handler` for `method` in place, without the builder-style move.
     * @param method the HTTP method to bind.
     * @param handler the handler to run when `method` matches.
     * @throws std::runtime_error if a handler for `method` already exists, even in constexpr.
     */
    void add_handler_in_place(interfaces::io::types::Method method, interfaces::HandlerFn handler)
    {
        // no consteval carve-out here, unlike add_handler() — dupes always throw
        if (m_handler.find(method)) {
            throw std::runtime_error(
                std::format(
                    "Handler for method {} already exists on path {}",
                    std::to_underlying(method),
                    m_path
                )
            );
        }
        m_handler.add_handler(method, std::move(handler));
    }

    /**
     * @brief Builder-style: sets which router this route sits under.
     * @param router_number the parent router's number.
     * @note Rvalue-qualified (`&&`).
     * @return `*this`, moved out.
     */
    constexpr Route<> set_base_router(std::size_t router_number) &&
    {
        m_base_router = router_number;
        return std::move(*this);
    }

    /**
     * @brief Builder-style: sets this route's own router number.
     * @param router_number the number identifying this route or router.
     * @note Rvalue-qualified (`&&`).
     * @return `*this`, moved out.
     */
    constexpr Route<> set_router_number(std::size_t router_number) &&
    {
        m_router_number = router_number;
        return std::move(*this);
    }

    /**
     * @brief Appends one middleware to this route's local chain, in place.
     * @param middleware the middleware function to append.
     */
    constexpr void add_middleware(interfaces::MiddlewareFn middleware)
    {
        m_local_middleware.add_middleware(std::move(middleware));
    }

    /**
     * @brief Gets this route's path, with any leading slash already stripped.
     * @return the stored path view.
     */
    [[nodiscard]] constexpr std::string_view get_path() const noexcept
    {
        return m_path;
    }

    /**
     * @brief Checks whether this route was already folded into a built `RouteHandler`.
     * @return true if `set_build()` has been called on this route.
     */
    [[nodiscard]] constexpr bool is_build() const noexcept
    {
        return m_is_build;
    }

    /**
     * @brief Gets the number of child routes hanging off this one.
     * @return the child route count.
     */
    [[nodiscard]] constexpr std::size_t get_child_routes() const noexcept
    {
        return m_child_routes;
    }

    /**
     * @brief Gets the router number this route is parented under.
     * @return the base router number.
     */
    [[nodiscard]] constexpr std::size_t get_base_router() const noexcept
    {
        return m_base_router;
    }

    /**
     * @brief Gets this route's own router number, meaningful only for branch nodes.
     * @return the router number.
     */
    [[nodiscard]] constexpr std::size_t get_router_number() const noexcept
    {
        return m_router_number;
    }

    /**
     * @brief Gets the handler table registered on this route.
     * @return reference to the per-method handler table.
     */
    [[nodiscard]] constexpr const Handler<MaxHandlerSize>& get_handlers() const noexcept
    {
        return m_handler;
    }

    /**
     * @brief Gets this route's local middleware chain.
     * @return reference to the middleware chain.
     */
    [[nodiscard]] constexpr const Middleware<MaxMiddlewareSize>& get_middlewares() const noexcept
    {
        return m_local_middleware;
    }

    /**
     * @brief Overwrites which router this route is parented under.
     * @param number the new base router number.
     */
    constexpr void update_base_router(const std::size_t& number) noexcept
    {
        m_base_router = number;
    }

    /**
     * @brief Overwrites this route's child-route count.
     * @param number the new child-route count.
     */
    constexpr void update_child_routes(const std::size_t& number) noexcept
    {
        m_child_routes = number;
    }

    /**
     * @brief Overwrites this route's own router number.
     * @param number the new router number.
     */
    constexpr void update_router_number(const std::size_t& number) noexcept
    {
        m_router_number = number;
    }

    /** @brief Marks this route as folded into a built `RouteHandler`, so later passes skip it. */
    constexpr void set_build() noexcept
    {
        m_is_build = true;
    }

    /** @brief Bumps the child-route count by one. */
    constexpr void increment_child_routes() noexcept
    {
        ++m_child_routes;
    }

private:
    std::string m_path;
    bool m_is_build;
    std::size_t m_router_number;
    std::size_t m_base_router;
    std::size_t m_child_routes;
    Handler<MaxHandlerSize> m_handler;
    Middleware<MaxMiddlewareSize> m_local_middleware;
};

} // namespace router
