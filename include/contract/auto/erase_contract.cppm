export module contract:auto_erase_contract;

import std;
import shared;
import :worker;
import :contract_state;
import :signal_tree;

export namespace contract {

template<std::size_t MaxCapacity = 1'024>
class AutoEraseContract
{
public:
    /** @brief Binds this guard to the slot it will erase on scope exit. */
    AutoEraseContract(
        std::uint32_t contract_id,
        Worker& worker,
        shared::ReleaseFunction& releaser,
        shared::ErrorHandler& error,
        SignalTree<MaxCapacity>& signal_tree
    ) noexcept :
        m_id{contract_id},
        m_worker{worker},
        m_releaser{releaser},
        m_error{error},
        m_signal_tree{signal_tree}
    {
    }

    AutoEraseContract(const AutoEraseContract&) = delete;
    AutoEraseContract& operator=(const AutoEraseContract&) = delete;
    AutoEraseContract(AutoEraseContract&&) = delete;
    AutoEraseContract& operator=(AutoEraseContract&&) = delete;

    /** @brief RAII guard dtor: empties the worker, releaser, and error slots. */
    ~AutoEraseContract() noexcept
    {
        m_worker.get() = Worker{};
        m_releaser.get() = nullptr;
        m_error.get() = nullptr;
    }

private:
    std::uint32_t m_id;
    std::reference_wrapper<Worker> m_worker;
    std::reference_wrapper<shared::ReleaseFunction> m_releaser;
    std::reference_wrapper<shared::ErrorHandler> m_error;
    std::reference_wrapper<SignalTree<MaxCapacity>> m_signal_tree;
};

} // namespace contract
