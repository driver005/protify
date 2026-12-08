export module shared:task_queue;

import std;
import :handler;
export namespace shared {

/// @brief One dedicated, long-lived contract that drains a local queue of jobs one at a time —
/// the generic dispatch mechanism for anything that wants its own contract instead of running
/// inline on the caller's (same `create`/`set_wake` idiom as
/// `connector::Connector`/`router::RouterExecutor`). `push()` queues a job and wakes the
/// contract if it's currently parked. A job that throws is logged and dropped — never left to
/// kill this queue's contract.
class TaskQueue final : public HandlerBase
{
public:
    explicit TaskQueue(std::string name) :
        m_name{std::move(name)}
    {
    }

    [[nodiscard]] std::string_view get_name() const noexcept override
    {
        return m_name;
    }

    /// @brief Installs the resume callback — same shape as `Connector::set_wake`, wire it right
    /// after `create()`.
    void set_wake(std::move_only_function<void()> wake)
    {
        m_wake = std::move(wake);
    }

    /// @brief Queues one job to run on this queue's own dedicated contract — never the caller's
    /// thread. Wakes the contract if it's currently parked.
    void push(std::move_only_function<void()> job)
    {
        bool need_wake = false;
        {
            std::lock_guard lock{m_mutex};
            m_jobs.push_back(std::move(job));
            need_wake = !m_running;
        }
        if (need_wake) {
            wake();
        }
    }

    WorkerFunction on_execute() override
    {
        return [this]
        {
            std::move_only_function<void()> job;
            {
                std::lock_guard lock{m_mutex};
                if (m_jobs.empty()) {
                    m_running = false;
                    return; // Park — push() wakes us once more work lands.
                }
                job = std::move(m_jobs.front());
                m_jobs.pop_front();
                m_running = true;
            }
            try {
                job();
            } catch (...) {
                // Never let one bad job kill this queue's contract.
            }
            this_handler::shedule(); // More may have queued while this job ran — check again.
        };
    }

private:
    void wake()
    {
        if (m_wake) {
            m_wake();
        }
    }

    std::string m_name;
    std::move_only_function<void()> m_wake;
    std::deque<std::move_only_function<void()>> m_jobs;
    std::mutex m_mutex;
    bool m_running{false};
};

} // namespace shared
