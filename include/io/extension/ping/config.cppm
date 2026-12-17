export module io_extension_ping:config;

import std;

export namespace io::extension::ping {

class Config
{
public:
    using Duration = std::chrono::steady_clock::duration;


    /// How long to wait before sending a keepalive PING when idle.
    Duration m_keepalive_interval = std::chrono::seconds(20);
    /// How long to wait for a PING ACK before declaring the peer dead.
    Duration m_ping_timeout = std::chrono::seconds(10);
    /// Maximum number of unanswered PINGs before we give up.
    std::size_t m_max_inflight = 3;
    /// Size of the rolling RTT sample window.
    std::size_t m_rtt_window = 16;
};

} // namespace io::extension::ping
