export module io_layer_http2:executor;

import std;
import shared;
import telemetry;
import io_buffering;
import :session;

export namespace io::layer::http2 {

/**
 * @brief Per-session HTTP/2 frame executor: owns frame parsing, decoupled from the socket read.
 * @note Socket receiver `feed()`s bytes in and returns; each executor turn parses one frame.
 * @warning Fixes the old stall where a coalesced trailing frame waited on a new read.
 * @note Parsing is serial per connection; parallelism comes from many connections.
 * @note One buffer, `m_handoff`: `feed()` splices onto its tail, `resume()` parses off its head.
 */
class SessionExecutor : public ::shared::HandlerBase
{
public:
    /**
     * @brief Binds the executor to the session it drains frames into.
     * @param session the owning flow's `Session`; must outlive this executor.
     */
    explicit SessionExecutor(
        Session& session,
        telemetry::Telemetry& telemetry
    ) noexcept :
        m_telemetry{&telemetry},
        m_session{session}
    {
    }

    /// @brief Contract-handler identity.
    [[nodiscard]] std::string_view get_name() const noexcept override
    {
        return "http2_session_executor";
    }

    /**
     * @brief Per-tick work: resume(), then reschedule or release — same pattern as the sync pair.
     * @return the callable the contract worker invokes on schedule.
     */
    ::shared::WorkerFunction on_execute() override
    {
        return [this]()
        {
            if (resume()) {
                ::shared::this_handler::shedule();
            } else {
                ::shared::this_handler::release();
            }
        };
    }

    /**
     * @brief Parses one frame off `m_handoff`, guarded against a concurrent drain by `m_resume`.
     * @note Returns false once closing, drained, and streamless, telling the caller to release.
     * @return false when closed and fully drained, true to keep rescheduling.
     */
    bool resume()
    {
        // Closed and nothing left to parse or serve — signal done so on_execute() releases.
        if (m_closing && m_handoff.get_view().empty() && m_session.get().is_idle()) {
            return false;
        }
        // Only parse if a drain isn't already running (guard).
        if (!get_resume()) {
            set_resume(true);
            auto& reader = m_handoff.get_view();
            if (!reader.empty()) {
                // WIREDUMP (temporary): dump what the parser is about to read off m_handoff.
                {
                    std::string hex;
                    std::size_t n = 0;
                    for (auto it = reader.begin(); it != reader.end() && n < 48; ++it, ++n) {
                        hex += std::format(
                            "{:02x} ",
                            static_cast<unsigned>(std::to_integer<std::uint8_t>(*it))
                        );
                    }
                    m_telemetry->warning(
                        "WIREDUMP",
                        "engine-preparse size={} bytes[{}]: {}",
                        reader.size(),
                        n,
                        hex
                    );
                }
                m_session.get().receive(reader);
            }
            set_resume(false);
        }
        return true;
    }

    /**
     * @brief Splices newly-read bytes onto `m_handoff` and returns; parsing happens later.
     * @warning Called on the socket receiver thread; the splice drains `view` empty.
     * @param view the receiver's freshly-read bytes; drained empty by the splice.
     */
    void feed(::io::buffering::BufferReader& view)
    {
        m_handoff.get_view().splice(view);
    }

    /**
     * @brief Requests a graceful stop; in-flight bytes still get parsed before release.
     * @note The owning flow polls the contract's `is_idle()` to learn when the drain finished.
     */
    void mark_close() noexcept
    {
        m_closing = true;
    }

private:
    /// @brief Reads the guard with acquire ordering, pairing with set_resume().
    [[nodiscard]] bool get_resume() const noexcept
    {
        return m_resume.load(std::memory_order_acquire);
    }

    /// @brief Sets the guard with release ordering.
    void set_resume(bool value) noexcept
    {
        m_resume.store(value, std::memory_order_release);
    }

    telemetry::Telemetry* m_telemetry{nullptr};
    std::reference_wrapper<Session> m_session;
    ::io::buffering::BufferWriter m_handoff;
    std::atomic<bool> m_resume{false};
    bool m_closing{false};
};

} // namespace io::layer::http2
