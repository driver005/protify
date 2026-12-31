module;
#include <cstddef>
export module router:builder;

import std;
import telemetry;
import :utils;
import :router;
import :consts;
import :handler;
import :middleware;
import :node;
import :tree;

export namespace router {


template<std::size_t MaxHandlerSize = 8, std::size_t MaxMiddlewareSize = 192>
class Route;
template<std::size_t MaxMiddlewareSize = 192>
class Router;

template<
    std::size_t RouterSize = 4'096,
    std::size_t MaxHandlerSize = 8,
    std::size_t MaxMiddlewareSize = 192>
class RouterContext
{
public:
    /**
     * @brief Sets up an empty context, with slots 0 and 1 reserved for root and fallback.
     * @note Routes live on the heap: an inline array would be ~7.4 MiB, blowing the stack.
     */
    RouterContext(telemetry::Telemetry& telemetry_service) :
        m_telemetry{&telemetry_service}
    {
        // Reserve both sentinel slots up front — RouteBuilder::build() assigns into them.
        m_routes.resize(2);
    }

    /**
     * @brief Appends a route to the flat array and bumps the base-router count for root routes.
     * @param route the route to store, moved into the backing array.
     * @return the slot index the route landed at — the handle for `operator[]`.
     * @warning Later calls reallocate the backing vector and invalidate earlier references.
     * @throws std::length_error if the context is already at `RouterSize`.
     */
    std::size_t add_route(Route<MaxHandlerSize, MaxMiddlewareSize> route)
    {
        // claim the next free slot and stash the route there
        const std::size_t SLOT_INDEX = m_router_size++;
        if (SLOT_INDEX >= RouterSize) {
            throw std::length_error("RouterContext is full");
        }
        const std::size_t BASE_ROUTER = route.get_base_router();
        m_routes.emplace_back(std::move(route));
        // base router (0) is the root — routes hanging straight off it get counted so the
        // root node's child count can be synced up later at build() time
        if (BASE_ROUTER == 0) {
            ++m_base_router_children;
        }
        return SLOT_INDEX;
    }

    /**
     * @brief Grabs a mutable reference to the route stored at `index`.
     * @param index position into the internal route array.
     * @return reference to the route at that slot.
     * @throws std::out_of_range if `index` is past the used range — no silent clamping.
     */
    Route<MaxHandlerSize, MaxMiddlewareSize>& operator[](std::size_t index)
    {
        // hard guard — out-of-range reads bounce instead of silently clamping
        if (index >= m_router_size) {
            throw std::out_of_range("RouterContext index out of bounds");
        }
        return m_routes[index]; // FIXME(clang-tidy): unchecked operator[], consider .at();
                                // non-constant array index
    }

    // TODO: figue out a way to make this function consteval
    /**
     * @brief Compiles every registered route into a flat, matchable `RouteHandler` trie.
     * @note Duplicate scopes merge into one node, and `flatten()` emits exact child offsets.
     * @return the fully built `RouteHandler`, moved out.
     */
    RouteHandler<> build()
    {
        // Turn the flat registration list into a canonical tree: duplicate scopes merge
        // into one node with the union of their method handlers. RouterTree::flatten()
        // then emits children contiguously, which makes every child offset exact.
        const auto SENTINEL = std::numeric_limits<std::size_t>::max();
        std::vector<RouteInput> inputs;
        inputs.reserve(m_router_size);
        for (std::size_t i = 0; i < m_router_size; ++i) {
            if (i == 0) {
                continue; // reserved root slot — the tree's own root is the table entry
            }
            const auto& route = m_routes[i];
            const auto parent = route.get_base_router() == SENTINEL ? 0 : route.get_base_router();
            inputs.push_back(
                RouteInput{
                    route.get_path(),
                    parent,
                    route.get_router_number(),
                    &route.get_handlers(),
                    &route.get_middlewares(),
                }
            );
        }

        RouteTree tree;
        tree.build(inputs);
        const auto flat = tree.flatten();

        RouteHandler<> handler{*m_telemetry};
        for (const auto& entry: flat) {
            handler.add_route(
                entry.kind,
                entry.segment,
                entry.children_offset,
                entry.handlers,
                entry.middlewares,
                entry.children_length
            );
        }

        m_telemetry->debug(
            "core/router",
            "finished building: {} registrations -> {} nodes ({} duplicates merged)",
            m_router_size,
            flat.size(),
            tree.merged_count()
        );

        return handler;
    }

    /**
     * @brief Hands out the next free router number and advances the process-wide counter.
     * @warning It reads like a getter but mutates a shared atomic; two calls give two numbers.
     * @note The counter is process-wide so numbers stay unique across `RouterContext` instances.
     * @return the router number claimed by this call.
     */
    std::size_t get_highest_router_number() noexcept
    {
        return s_global_router_number.fetch_add(1, std::memory_order_relaxed);
    }

    /**
     * @brief Gets how many routes, including the reserved root and fallback slots, are stored.
     * @return the live route count.
     */
    [[nodiscard]] constexpr std::size_t get_router_size() const noexcept
    {
        return m_router_size;
    }

    /**
     * @brief Gets how many routes hang directly off the base (root) router.
     * @return the base-router child count.
     */
    [[nodiscard]] constexpr std::size_t get_base_router_children() const noexcept
    {
        return m_base_router_children;
    }

    /**
     * @brief Decrements the base-router child count, clamped at zero.
     * @note Clamps instead of wrapping — unsigned underflow would be far worse.
     */
    constexpr void decrement_base_router_children() noexcept
    {
        // stay clamped at zero instead of wrapping — unsigned underflow would be way worse
        if (m_base_router_children > 0) {
            --m_base_router_children;
        }
    }


private:
    class RouterBuildingHelper
    {
    public:
        EdgeKind m_kind{EdgeKind::PATH};
        std::string m_literal;
        Handler<MaxHandlerSize> m_handlers{};
        Middleware<MaxMiddlewareSize> m_middlewares{};
        std::size_t m_children{0};
        std::size_t m_router_number{0};
    };

    /**
     * @brief Classifies a path segment into an edge kind and, for literals, its text.
     * @param path `"*"` for wildcard, a leading `:` for a param, anything else a literal.
     * @note An empty path is the scope-root resource, merged into its parent at build time.
     * @return pair of detected `EdgeKind` and literal view, empty for wild and param.
     */
    static constexpr std::pair<EdgeKind, std::string_view>
    determine_node_kind(std::string_view path)
    {
        // an empty path is the scope-root resource (`web::resource("")`): it is
        // merged into its parent router node at build time, so classify it as a
        // path node with an empty literal.
        if (path.empty()) {
            return std::make_pair(EdgeKind::PATH, std::string_view{});
        }

        // exact "*" segment is the wildcard edge, no literal text attached
        if (path == "*") {
            return std::make_pair(EdgeKind::WILD, std::string_view{});
        }

        // leading ":" marks a param segment, also no literal text needed
        if (path.front() == ':') {
            return std::make_pair(EdgeKind::PARAM, std::string_view{});
        }

        // anything else is a plain literal path segment
        return std::make_pair(EdgeKind::PATH, path);
    }

    /**
     * @brief Finds the row a route with the given base router should land in.
     * @param table the in-progress table of rows, indexed by parent router position.
     * @param route the route being placed; its base router selects the target row.
     * @return `0` for a sentinel-parented route, else one past the parent router's row.
     * @throws std::runtime_error if the parent router is not in `table` yet.
     */
    static std::size_t resolve_target_row(
        const std::vector<std::vector<RouterBuildingHelper>>& table,
        const Route<MaxHandlerSize, MaxMiddlewareSize>& route
    )
    {
        // sentinel base router (root/fallback) always lands in row 0
        if (route.get_base_router() == std::numeric_limits<std::size_t>::max()) {
            return 0;
        }

        // find the parent router's row so this node can be placed right after it
        auto row_iterator = std::ranges::find_if(
            table,
            [&](const auto& row)
            {
                return std::ranges::any_of(
                    row,
                    [&](const auto& node)
                    {
                        return node.m_router_number == route.get_base_router();
                    }
                );
            }
        );

        // parent has to already be in the table by the time a child shows up here
        if (row_iterator == table.end()) {
            throw std::runtime_error(
                std::format(
                    "Parent router with number {} not found for route {}",
                    route.get_base_router(),
                    route.get_path()
                )
            );
        }

        return static_cast<std::size_t>(std::distance(table.begin(), row_iterator)) + 1;
    }

    /**
     * @brief Places one route into the intermediate build table, as a branch or a leaf.
     * @param route the route to place; a nonzero child count marks it a branch node.
     * @param table the in-progress table of rows, grown with `resize()` as needed.
     * @note Branch nodes get their own router number; leaves are always tagged `0`.
     * @warning Routes already flagged `is_build()` are skipped, so a second pass drops them.
     * @throws std::runtime_error if its parent router is not in `table` yet.
     */
    constexpr void insert_route(
        Route<MaxHandlerSize, MaxMiddlewareSize>& route,
        std::vector<std::vector<RouterBuildingHelper>>& table
    )
    { // FIXME(clang-tidy): readability-function-cognitive-complexity — needs decomposition
        // already folded into the table by an earlier build() pass — skip, don't double-add,
        // lowkey that's what keeps a second build() call from silently dropping routes
        if (route.is_build()) {
            return;
        }

        auto [kind, literal] = determine_node_kind(route.get_path());
        std::size_t router_number = 0;


        // child count > 0 means this route is actually a router/branch node — it gets its
        // own router_number tag so its future children can find it; a leaf route tags 0
        // instead since nothing parents off a leaf
        if (route.get_child_routes() != 0) {
            // routers can only be plain literal segments — param/wildcard routers make no sense
            switch (kind) {
                case EdgeKind::PATH:
                case EdgeKind::PARAM:
                case EdgeKind::WILD:
                    break;
            }

            router_number = route.get_router_number();
        }

        const std::size_t NEW_IDX = resolve_target_row(table, route);

        // grow the table if this row doesn't exist yet
        if (NEW_IDX >= table.size()) {
            table.resize(NEW_IDX + 1);
        }

        // stash the node in its row, tagged with its own router_number (0 for a leaf)
        table[NEW_IDX].push_back(
            RouterBuildingHelper{
                // FIXME(clang-tidy): unchecked operator[], consider .at()
                kind,
                std::string{literal},
                route.get_handlers(),
                route.get_middlewares(),
                route.get_child_routes(),
                router_number,
            }
        );

        route.set_build();
    }

    // Middleware<MaxMiddlewareSize> m_middlewares;
    std::vector<Route<MaxHandlerSize, MaxMiddlewareSize>> m_routes{};
    telemetry::Telemetry* m_telemetry{nullptr};
    std::size_t m_router_size{2};
    // Shared across every RouterContext<RouterSize, MaxHandlerSize, MaxMiddlewareSize> instance
    // in the process — see get_highest_router_number()'s own doc comment for why this can't be
    // a per-instance counter. Starts at 1, same as the old per-instance default.
    static inline std::atomic<std::size_t> s_global_router_number{1};
    std::size_t m_base_router_children{0};
};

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

template<std::size_t MaxMiddlewareSize = 192>
class Router
{
public:
    // constexpr Router() : m_ctx{}, m_router_number{0}, m_router_index{0} {}

private:
    /**
     * @brief Registers a scope path as a chain of nested router nodes.
     * @param ctx the shared context the nodes are added to.
     * @param path bare segments, possibly `/`-separated.
     * @param router_number the number kept by the deepest node.
     * @param chain appended with every node index, root segment first.
     * @return the index of the deepest node.
     */
    static constexpr std::size_t register_path(
        RouterContext<>& ctx,
        std::string_view path,
        std::size_t router_number,
        std::vector<std::size_t>& chain
    )
    {
        std::vector<std::string_view> segments;
        for (const auto part: RoutePath::split(path)) {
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
        m_router_index = register_path(ctx, path, m_router_number, chain);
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
