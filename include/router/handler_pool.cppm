export module router:handler_pool;

import std;
import interfaces;
import :consts;

export namespace router {

template<std::size_t MaxHandlerSize>
class HandlerPool
{
public:
    /** @brief Sets up an empty handler pool. */
    constexpr HandlerPool() = default;

    /**
     * @brief Looks up a handler at `idx` plus the offset packed for `method`.
     * @param idx base offset into the pool — the node's first handler slot.
     * @param handler_mask the packed method-to-offset mask for the node being queried.
     * @param method the HTTP method being looked up.
     * @warning No bounds check on `idx + offset`; a stale pair reads out of bounds silently.
     * @return the matching handler, or `nullptr` when the lane is unset.
     */
    [[nodiscard]] constexpr interfaces::HandlerFn find(
        std::size_t idx,
        const HandlerMask& handler_mask,
        interfaces::io::types::Method method
    ) const noexcept
    {
        const std::uint16_t OFFSET = handler_mask[std::to_underlying(method)];
        return OFFSET != 0xFF'FF ? m_handler[idx + OFFSET]
                                 : nullptr; // FIXME(clang-tidy): unchecked operator[], consider
                                            // .at(); non-constant array index
    }

    /**
     * @brief Appends `handler` at the next free slot, with no reordering and no dedup.
     * @param handler the handler function to store.
     * @throws std::runtime_error if the pool is already at capacity.
     */
    constexpr void add_handler(interfaces::HandlerFn handler)
    {
        // pool's at capacity — nothing to do but throw, no cap, no silent drop
        if (m_handler_index >= MaxHandlerSize) {
            throw std::runtime_error(
                "HandlerSize cannot be greater than MaxHandlerSize due to "
                "offerflow limitations, please check "
                "your routes"
            );
        }

        // append at the next free slot
        m_handler[m_handler_index++] = std::move(
            handler
        ); // FIXME(clang-tidy): unchecked operator[], consider .at(); non-constant array index
    }

    /**
     * @brief Gets a mutable iterator to the start of the active range.
     * @return iterator to the first stored handler.
     */
    constexpr auto begin() noexcept
    {
        return m_handler.begin();
    }

    /**
     * @brief Gets a mutable iterator to the end of the active range.
     * @return iterator one past the last stored handler, not the array's physical end.
     */
    constexpr auto end() noexcept
    {
        return m_handler.begin() + m_handler_index;
    }

    /**
     * @brief Gets a const iterator to the start of the active range.
     * @return iterator to the first stored handler.
     */
    [[nodiscard]] constexpr auto begin() const noexcept
    {
        return m_handler.begin();
    }

    /**
     * @brief Gets a const iterator to the end of the active range.
     * @return iterator one past the last stored handler, not the array's physical end.
     */
    [[nodiscard]] constexpr auto end() const noexcept
    {
        return m_handler.begin() + m_handler_index;
    }

    /**
     * @brief Gets a mutable reference to the active handler count.
     * @warning Callers can stomp the count and desync it from what is actually stored.
     * @return reference to the handler index/count.
     */
    constexpr std::uint16_t& get_size() noexcept
    {
        return m_handler_index;
    }

private:
    std::array<interfaces::HandlerFn, MaxHandlerSize> m_handler{};
    std::uint16_t m_handler_index{0};
};

} // namespace router
