export module contract:contract_thread_pool;

import std;
import telemetry;
import :contract_group;

export namespace contract {

template<std::size_t MaxCapacity = 1'024>
class ContractThreadPool
{
public:
    /**
     * @brief Spins up `thread_count` workers, each looping over `group`.
     * @param group the contract group these threads pull work from.
     * @param thread_count how many worker threads to start.
     */
    explicit ContractThreadPool(
        ContractGroup<MaxCapacity>& group,
        std::size_t thread_count = std::thread::hardware_concurrency(),
        telemetry::TelemetryRef telemetry_service = {}
    ) :
        m_group{group},
        m_running{true},
        m_telemetry{telemetry_service}
    {
        m_telemetry.important("core/thread_pool", "starting {} threads", thread_count);
        m_telemetry.event(
            "contract.thread_pool.started",
            {{"thread_count", std::to_string(thread_count)}}
        );
        // Spin up each worker thread, all running the same loop against the shared group.
        for (std::size_t i = 0; i < thread_count; ++i) {
            m_workers.emplace_back(&ContractThreadPool::worker_loop, this);
        }
    }

    ContractThreadPool(const ContractThreadPool&) = delete;
    ContractThreadPool& operator=(const ContractThreadPool&) = delete;
    ContractThreadPool(ContractThreadPool&&) = delete;
    ContractThreadPool& operator=(ContractThreadPool&&) = delete;

    /** @brief Clears the running flag and joins every worker thread. */
    ~ContractThreadPool()
    {
        // Flip the flag first so every worker_loop() sees it and exits its own loop...
        m_running = false;
        // ...then join each thread, waiting for them to actually wrap up.
        for (auto& worker_thread: m_workers) {
            if (worker_thread.joinable()) {
                m_telemetry.debug("core/thread_pool", "joining thread {}", worker_thread.get_id());
                worker_thread.join();
            }
        }
    }

private:
    /**
     * @brief Per-thread loop: init the handler context, then drain ready contracts.
     * @note Sleeps 1 ms per pass; sync io contracts reschedule constantly, so a long sleep stalls.
     */
    void worker_loop()
    {
        std::uint64_t dynamic_bias = 0;
        // Ensure the ContractGroup is initialized in this thread context
        m_group.get().init();
        while (m_running) {
            // Pull and run the next ready contract, then back off briefly before the next pass.
            m_group.get().process_next_contract(dynamic_bias);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    std::reference_wrapper<ContractGroup<MaxCapacity>> m_group;
    std::vector<std::thread> m_workers;
    std::atomic<bool> m_running;
    telemetry::TelemetryRef m_telemetry;
};

} // namespace contract
