export module contract:signal_tree;

import std;
import :consts;
import :node;

export namespace contract {

template<std::size_t MaxCapacity = 1'024>
    requires(MaxCapacity > 0 && MaxCapacity % 512 == 0)
class SignalTree
{
    static constexpr std::size_t NUM_ROUTERS = MaxCapacity / 512;

public:
    /** @brief Builds a tree with every router zeroed and nothing scheduled. */
    SignalTree() = default;

    /**
     * @brief Schedules `contract_id` by routing it down to its router and bit.
     * @param contract_id the contract id to schedule.
     * @throws std::out_of_range if `contract_id` is at or past `MaxCapacity`.
     */
    void schedule(std::uint32_t contract_id)
    {
        // Guard clause — an id past MaxCapacity's cooked, no router exists to route it to.
        if (contract_id >= MaxCapacity) {
            throw std::out_of_range("ID exceeds maximum capacity");
        }
        // Split into which router owns it and its local id within that router's 512-wide span.
        const std::size_t ROUTER_IDX = contract_id / 512;
        m_routers[ROUTER_IDX].schedule(
            contract_id % 512
        ); // FIXME(clang-tidy): unchecked operator[], consider .at(); non-constant array index
    }

    /**
     * @brief Deschedules `contract_id`, the mirror of schedule().
     * @param contract_id the contract id to deschedule.
     * @throws std::out_of_range if `contract_id` is at or past `MaxCapacity`.
     */
    void deschedule(std::uint32_t contract_id)
    {
        // Guard clause, same deal as schedule() above.
        if (contract_id >= MaxCapacity) {
            throw std::out_of_range("ID exceeds maximum capacity");
        }
        const std::size_t ROUTER_IDX = contract_id / 512;
        m_routers[ROUTER_IDX].deschedule(
            contract_id % 512
        ); // FIXME(clang-tidy): unchecked operator[], consider .at(); non-constant array index
    }

    /**
     * @brief Atomically claims and returns the next free contract id.
     * @throws std::runtime_error once `MaxCapacity` is reached; no ids are left.
     * @return a freshly claimed, previously unused contract id.
     */
    [[nodiscard]] std::uint32_t free_contract_id()
    {
        std::uint32_t current = m_next_id.load(std::memory_order_relaxed);
        // CAS loop — claim the current counter value and bump it, retrying if another thread
        // beat us to it (in which case `current` gets refreshed automatically by the failed
        // CAS).
        while (true) {
            if (current >= MaxCapacity) {
                throw std::runtime_error("Maximum capacity reached");
            }
            if (m_next_id.compare_exchange_weak(
                    current,
                    current + 1U,
                    std::memory_order_relaxed,
                    std::memory_order_relaxed
                )) {
                return current;
            }
        }
    }

    /**
     * @brief Finds the next ready contract id, alternating which end is checked first.
     * @param bias in/out state, passed down and flipped when a result is found.
     * @return the next ready id, or `std::nullopt` when nothing is scheduled.
     */
    [[nodiscard]] std::optional<std::uint32_t> next(std::uint64_t& bias) const
    {
        const bool PREFER_RIGHT = (bias & BIAS_FLAG) != 0;

        // Walk every router, starting from whichever end the top bias bit prefers, so
        // ties don't always resolve toward the same router.
        for (std::size_t i = 0; i < NUM_ROUTERS; ++i) {
            const std::size_t IDX = PREFER_RIGHT ? (NUM_ROUTERS - 1 - i) : i;
            if (auto result = m_routers[IDX].select_child_index(
                    bias,
                    IDX,
                    BIAS_FLAG >> 1
                )) { // FIXME(clang-tidy): unchecked operator[], consider .at(); non-constant
                     // array index
                // Found one — flip the top bias bit so next call favors the other end.
                bias ^= BIAS_FLAG;
                return result;
            }
        }

        return std::nullopt;
    }

private:
    std::array<Node<true>, NUM_ROUTERS> m_routers{};
    std::atomic<std::uint32_t> m_next_id;
};
} // namespace contract
