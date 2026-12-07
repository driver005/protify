export module io_base_engine:completion_queue;

import std;
import :types;

export namespace io::base::engine {

/** @brief Thread-safe hand-off queue between completion callbacks and the reactor loop. */
class CompletionQueue
{
public:
    CompletionQueue() = default;

    CompletionQueue(const CompletionQueue&) = delete;
    CompletionQueue& operator=(const CompletionQueue&) = delete;
    CompletionQueue(CompletionQueue&&) = delete;
    CompletionQueue& operator=(CompletionQueue&&) = delete;

    ~CompletionQueue() = default;

    void push(IoCompletion completion)
    {
        std::scoped_lock lock{m_mutex};
        m_completions.push_back(completion);
    }

    [[nodiscard]] std::optional<IoCompletion> try_pop()
    {
        std::scoped_lock lock{m_mutex};
        if (m_completions.empty()) {
            return std::nullopt;
        }
        IoCompletion completion = m_completions.front();
        m_completions.pop_front();
        return completion;
    }

    [[nodiscard]] bool empty() const
    {
        std::scoped_lock lock{m_mutex};
        return m_completions.empty();
    }

    [[nodiscard]] std::size_t size() const
    {
        std::scoped_lock lock{m_mutex};
        return m_completions.size();
    }

private:
    mutable std::mutex m_mutex{};
    std::deque<IoCompletion> m_completions{};
};

} // namespace io::base::engine
