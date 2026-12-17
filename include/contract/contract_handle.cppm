export module contract:contract_handle;

import std;

export namespace contract {

template<std::size_t MaxCapacity>
class ContractGroup;

template<std::size_t MaxCapacity = 1'024>
class Contract
{
public:
    /**
     * @brief Wraps a handle to one contract slot inside `group`.
     * @param group the owning `ContractGroup` holding the actual state.
     * @param local_id this contract's slot id within `group`.
     * @param release_done shared latch set once the releaser ran; may be null.
     */
    Contract(
        ContractGroup<MaxCapacity>& group,
        std::uint32_t local_id,
        std::shared_ptr<std::atomic<bool>> release_done = nullptr
    ) noexcept :
        m_group{group},
        m_local_id{local_id},
        m_release_done{std::move(release_done)}
    {
    }

    /** @brief Puts this contract back on the run queue. */
    void schedule();

    /** @brief Pulls this contract off the run queue, parked but not released. */
    void deschedule();

    /** @brief Marks this contract for teardown; there is no coming back. */
    void release();

    /// @brief This contract's slot id inside its group.
    [[nodiscard]] std::uint32_t id() const noexcept
    {
        return m_local_id;
    }

    /**
     * @brief Blocks until this contract's releaser ran or `timeout` elapses.
     * @note The only safe way to destroy what the worker captures: `release()` alone races.
     * @param timeout how long to wait before giving up.
     * @return true if the releaser definitely ran, false on timeout.
     */
    bool wait_release(std::chrono::milliseconds timeout) const noexcept
    {
        if (!m_release_done) {
            return true;
        }
        const auto DEADLINE = std::chrono::steady_clock::now() + timeout;
        while (!m_release_done->load(std::memory_order_acquire)) {
            if (std::chrono::steady_clock::now() >= DEADLINE) {
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return true;
    }

private:
    std::reference_wrapper<ContractGroup<MaxCapacity>> m_group;
    std::uint32_t m_local_id;
    std::shared_ptr<std::atomic<bool>> m_release_done{};
};

} // namespace contract
