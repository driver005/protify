export module router:router_context;

import std;
import telemetry;
import :route;
import :route_input;
import :flat_route;
import :route_tree;
import :route_handler;

export namespace router {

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
    RouterContext(telemetry::TelemetryRef telemetry_service = {}) :
        m_telemetry{telemetry_service}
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

        RouteHandler<> handler{m_telemetry};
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

        m_telemetry.debug(
            "core/router",
            "finished building: {} registrations -> {} nodes ({} duplicates merged)",
            m_router_size,
            flat.size(),
            tree.merged_count()
        );

        return handler;
    }

    /**
     * @brief Hands out the next free router number and advances this context's counter.
     * @warning It reads like a getter but mutates state; two calls give two numbers.
     * @return the router number claimed by this call.
     */
    std::size_t get_highest_router_number() noexcept
    {
        return m_next_router_number++;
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
    std::vector<Route<MaxHandlerSize, MaxMiddlewareSize>> m_routes{};
    telemetry::TelemetryRef m_telemetry;
    std::size_t m_router_size{2};
    std::size_t m_next_router_number{1};
    std::size_t m_base_router_children{0};
};

} // namespace router
