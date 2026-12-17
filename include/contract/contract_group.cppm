export module contract:contract_group;

import std;
import telemetry;
import shared;
import :contract_handle;
import :contract_state;
import :worker;
import :auto_erase_contract;
import :auto_clear_execute_flag;
import :signal_tree;

export namespace contract {

template<std::size_t MaxCapacity = 1'024>
class ContractGroup : shared::HandlerInterface
{
public:
    /**
     * @brief Builds an empty group and registers it as this thread's handler.
     * @note Signal tree and worker, releaser, and error arrays all start empty.
     */
    ContractGroup(telemetry::TelemetryRef telemetry_service = {}) :
        m_telemetry{telemetry_service}
    {
        init();
    }

    /**
     * @brief Registers this group as the thread-local handler for the current thread.
     * @note Call it on every thread that touches the group, not just once globally.
     */
    void init()
    {
        shared::this_handler::current = this;
    }

    /**
     * @brief Registers a new worker and returns a Contract handle for it.
     * @param name the worker's name, used for logging.
     * @param worker the callable that runs when this contract executes.
     * @param releaser optional cleanup callable that runs on release.
     * @param error_handler optional handler for exceptions; null means rethrow.
     * @param state the initial state to create the contract in.
     * @note SCHEDULED and RELEASED start scheduled immediately; IDLE waits.
     * @note EXECUTING is not valid at creation and only logs an error.
     * @return a Contract handle bound to the new worker's slot.
     */
    Contract<MaxCapacity> create(
        std::string_view name,
        const shared::WorkerFunction& worker,
        shared::ReleaseFunction releaser = nullptr,
        shared::ErrorHandler error_handler = nullptr,
        ContractState state = ContractState::SCHEDULED
    )
    {
        // Claim a slot first, then decide what to do with it based on the requested state.
        const std::uint32_t CONTRACT_ID =
            add_worker(Worker{worker, state}, std::move(releaser), std::move(error_handler));
        switch (state) {
            case ContractState::SCHEDULED:
            case ContractState::RELEASED:
                {
                    // Both SCHEDULED and RELEASED start life on the run queue right away.
                    m_signal_tree.schedule(CONTRACT_ID);
                    break;
                }
            case ContractState::IDLE:
                // IDLE just sits there until something schedules it later.
                break;
            case ContractState::EXECUTING:
                // Not a valid state to hand in at creation time — log it instead of scheduling.
                m_telemetry.error("core/contract", "add_contract in EXECUTING state");
                m_telemetry.event(
                    "contract.worker.invalid_state",
                    {{"contract_id", std::to_string(CONTRACT_ID)}}
                );
        }

        return Contract<MaxCapacity>{*this, CONTRACT_ID, m_release_done[CONTRACT_ID]};
    }

    /**
     * @brief Puts the worker identified by `contract_id` on the run queue.
     * @warning Fatal-logs, does not throw, when the worker is already scheduled.
     * @param contract_id the worker's id to schedule.
     */
    void schedule(std::uint32_t contract_id) override
    {
        if (m_workers[contract_id].is_released()) { // FIXME(clang-tidy): unchecked operator[],
                                                    // consider .at(); non-constant array index
            return;
        }

        // Guard clause — scheduling an already-scheduled worker's an L, a logic error upstream.
        if (m_workers[contract_id].is_scheduled()) { // FIXME(clang-tidy): unchecked operator[],
                                                     // consider .at(); non-constant array index
            m_telemetry.event(
                "contract.worker.fatal",
                {{"contract_id", std::to_string(contract_id)}, {"reason", "already_scheduled"}}
            );
            m_telemetry.fatal("core/contract", "worker {} already scheduled", contract_id);
            return;
        }

        // Flip the worker's own flag first, and only touch the signal tree if that actually
        // took (it won't if another thread raced in and claimed it first).
        if (m_workers[contract_id].schedule()) { // FIXME(clang-tidy): unchecked operator[],
                                                 // consider .at(); non-constant array index
            m_signal_tree.schedule(contract_id);
        };
    }

    /**
     * @brief Pulls the worker off the run queue and marks it IDLE.
     * @warning Fatal-logs when the worker is not currently scheduled.
     * @param contract_id the worker's id to deschedule.
     */
    void deschedule(std::uint32_t contract_id) override
    {
        if (m_workers[contract_id].is_released()) { // FIXME(clang-tidy): unchecked operator[],
                                                    // consider .at(); non-constant array index
            return;
        }
        // Happy path — actually scheduled, so pull it off the tree and mark it IDLE.
        if (m_workers[contract_id].is_scheduled()) { // FIXME(clang-tidy): unchecked operator[],
                                                     // consider .at(); non-constant array index
            m_signal_tree.deschedule(contract_id);
            m_workers[contract_id].add_flags(
                ContractState::IDLE
            ); // FIXME(clang-tidy): unchecked operator[], consider .at();
               // non-constant array index
            return;
        }

        // Not scheduled to begin with — nothing to pull off, log loud instead of no-op'ing.
        m_telemetry.event(
            "contract.worker.fatal",
            {{"contract_id", std::to_string(contract_id)}, {"reason", "not_found_on_deschedule"}}
        );
        m_telemetry.fatal("core/contract", "worker {} not found on deschedule", contract_id);
    }

    /**
     * @brief Marks the worker for release and schedules it so the releaser runs.
     * @note Bypasses `schedule()`, which bails on a released worker by design.
     * @param contract_id the worker's id to release.
     */
    void release(std::uint32_t contract_id) override
    {
        auto& worker = m_workers[contract_id]; // FIXME(clang-tidy): unchecked operator[],
                                               // consider .at(); non-constant array index

        // Mark it released first — that's the flag process_next_contract() checks to decide
        // whether to run the releaser instead of the worker.
        worker.add_flags(ContractState::RELEASED);

        // Already on the run queue — nothing to do, the releaser will get picked up.
        if (worker.is_scheduled()) {
            return;
        }

        // Otherwise force it onto the tree directly. Can't go through schedule(): that bails on
        // a RELEASED worker (by design, for normal scheduling), which would leave the releaser
        // stranded and every `wait_release()` on the owner timing out.
        if (worker.schedule()) {
            m_signal_tree.schedule(contract_id);
        }
        // worker.schedule() returning false means the slot is currently EXECUTING; it still set
        // the SCHEDULED bit, and AutoClearExecuteFlag re-adds the id once that run returns.
    }

    /**
     * @brief Runs the next ready contract: its releaser or its worker.
     * @warning Exceptions go to the error handler, or are rethrown with none installed.
     * @param bias_flags rotating bias state kept across calls to keep scheduling fair.
     * @return true if a contract ran, false when nothing was ready or another thread won.
     */
    bool process_next_contract(std::uint64_t& bias_flags)
    {
        // This is a fast, lock-free bit-scan.
        auto ready_id = m_signal_tree.next(bias_flags);

        // Nothing ready this pass — bail, nothing to run.
        if (!ready_id) {
            return false;
        }

        auto& worker = m_workers[*ready_id]; // FIXME(clang-tidy): unchecked operator[], consider
                                             // .at(); non-constant array index
        auto& releaser = m_releasers[*ready_id]; // FIXME(clang-tidy): unchecked operator[],
                                                 // consider .at(); non-constant array index
        auto& error = m_errors[*ready_id]; // FIXME(clang-tidy): unchecked operator[], consider
                                           // .at(); non-constant array index

        // Only proceed if this call actually wins the claim, no cap — another thread could've
        // grabbed the same ready id first, in which case there's nothing left for us to do here.
        if (worker.try_claim_execution()) {
            m_signal_tree.deschedule(*ready_id);

            shared::this_handler::current_id = *ready_id;

            // Released contracts get torn down via the releaser instead of re-running worker().
            if (worker.is_released()) {
                m_telemetry.debug("core/contract", "cycle: worker {} released", *ready_id);
                AutoEraseContract<MaxCapacity> erase_guard{*ready_id, worker, releaser, error, m_signal_tree};
                try {
                    if (releaser) {
                        releaser();
                    }
                    // Tells a destroy-side waiter that the owner is now safe to free.
                    if (m_release_done[*ready_id]) {
                        m_release_done[*ready_id]->store(true, std::memory_order_release);
                    }
                } catch (...) {
                    m_telemetry.warning("core/contract", "released worker {} error", *ready_id);
                    m_telemetry.event(
                        "contract.worker.execution_failed",
                        {{"contract_id", std::to_string(*ready_id)}, {"phase", "released"}}
                    );
                    if (error) {
                        error(std::current_exception());
                    } else {
                        // Rethrow if no error handler is set, allowing it to propagate to the
                        // caller or terminate the program
                        throw;
                    }
                }
            } else {
                // Normal scheduled run — call the worker itself.
                AutoClearExecuteFlag<MaxCapacity> clear_guard{worker, *ready_id, m_signal_tree, m_telemetry};
                try {
                    worker();
                } catch (...) {
                    m_telemetry.warning("core/contract", "scheduled worker {} error", *ready_id);
                    m_telemetry.event(
                        "contract.worker.execution_failed",
                        {{"contract_id", std::to_string(*ready_id)}, {"phase", "executing"}}
                    );
                    if (error) {
                        error(std::current_exception());
                    } else {
                        // Rethrow if no error handler is set, allowing it to propagate to the
                        // caller or terminate the program
                        throw;
                    }
                }
            }

            shared::this_handler::current_id = std::numeric_limits<std::uint32_t>::max();
            return true;
        }

        // Another thread got there first — nothing ran in this pass.
        return false;
    }


private:
    /**
     * @brief Claims a free contract id and installs the worker, releaser, and error handler.
     * @param worker the worker to install.
     * @param releaser the releaser to install.
     * @param error_handler the error handler to install.
     * @return the freshly claimed contract id.
     */
    std::uint32_t
    add_worker(Worker worker, shared::ReleaseFunction releaser, shared::ErrorHandler error_handler)
    {
        // Claim a fresh id, then drop each piece into its matching slot array.
        std::uint32_t id = m_signal_tree.free_contract_id();
        m_workers[id] = std::move(worker);     // FIXME(clang-tidy): unchecked operator[], consider
                                               // .at(); non-constant array index
        m_releasers[id] = std::move(releaser); // FIXME(clang-tidy): unchecked operator[], consider
                                               // .at(); non-constant array index
        m_errors[id] = std::move(error_handler); // FIXME(clang-tidy): unchecked operator[],
                                                 // consider .at(); non-constant array index
        m_release_done[id] = std::make_shared<std::atomic<bool>>(false);
        return id;
    }


    telemetry::TelemetryRef m_telemetry;
    SignalTree<MaxCapacity> m_signal_tree{};
    std::array<Worker, MaxCapacity> m_workers{};
    std::array<shared::ReleaseFunction, MaxCapacity> m_releasers{};
    std::array<shared::ErrorHandler, MaxCapacity> m_errors{};
    // One "releaser has run" latch per slot, shared with the Contract handle. See
    // Contract::wait_release().
    std::array<std::shared_ptr<std::atomic<bool>>, MaxCapacity> m_release_done{};
};

template<std::size_t MaxCapacity>
void Contract<MaxCapacity>::schedule()
{
    m_group.get().schedule(m_local_id);
}

template<std::size_t MaxCapacity>
void Contract<MaxCapacity>::deschedule()
{
    m_group.get().deschedule(m_local_id);
}

template<std::size_t MaxCapacity>
void Contract<MaxCapacity>::release()
{
    m_group.get().release(m_local_id);
}

} // namespace contract
