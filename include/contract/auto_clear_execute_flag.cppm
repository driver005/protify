export module contract:auto_clear_execute_flag;

import std;
import telemetry;
import :worker;
import :contract_state;
import :signal_tree;

export namespace contract {

template<std::size_t MaxCapacity = 1'024>
class AutoClearExecuteFlag
{
public:
    /** @brief Binds this guard to the worker whose EXECUTING flag it clears. */
    AutoClearExecuteFlag(
        Worker& worker,
        std::uint32_t contract_id,
        SignalTree<MaxCapacity>& signal_tree,
        telemetry::TelemetryRef telemetry_service = {}
    ) noexcept :
        m_worker{worker},
        m_id{contract_id},
        m_signal_tree{signal_tree},
        m_telemetry{telemetry_service}
    {
    }

    AutoClearExecuteFlag(const AutoClearExecuteFlag&) = delete;
    AutoClearExecuteFlag& operator=(const AutoClearExecuteFlag&) = delete;
    AutoClearExecuteFlag(AutoClearExecuteFlag&&) = delete;
    AutoClearExecuteFlag& operator=(AutoClearExecuteFlag&&) = delete;

    /**
     * @brief RAII guard dtor: clears EXECUTING and reschedules if SCHEDULED returned.
     * @note Never lets an exception escape a destructor; logs instead.
     */
    ~AutoClearExecuteFlag() noexcept
    {
        try {
            // Clear EXECUTING and grab the pre-clear flags in one shot.
            auto prev = m_worker.get().fetch_and(~ContractState::EXECUTING);

            // A SCHEDULED flag got set again mid-run (someone called schedule() while this
            // was executing) — put it back on the tree so that request doesn't get dropped.
            if ((prev & ContractState::SCHEDULED) == ContractState::SCHEDULED) {
                m_signal_tree.get().schedule(m_id);
            }
        } catch (...) {
            // Never let an exception escape a destructor — log it loud instead.
            m_telemetry.event(
                "contract.autoclear.fatal",
                {{"contract_id", std::to_string(m_id)}}
            );
            m_telemetry.fatal("core/contract", "exception in ~AutoClearExecuteFlag");
        }
    }

private:
    std::reference_wrapper<Worker> m_worker;
    std::uint32_t m_id;
    std::reference_wrapper<SignalTree<MaxCapacity>> m_signal_tree;
    telemetry::TelemetryRef m_telemetry;
};

} // namespace contract
