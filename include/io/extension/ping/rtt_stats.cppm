export module io_extension_ping:rtt_stats;

import std;

export namespace io::extension::ping {

class RttStats
{
public:
    using Duration = std::chrono::steady_clock::duration;


    Duration m_srtt{};   ///< smoothed RTT (EWMA, α=0.125)
    Duration m_rttvar{}; ///< RTT variance (EWMA, β=0.25)
    Duration m_min_rtt{Duration::max()};
    Duration m_max_rtt{};
    std::size_t m_samples{0};
};

} // namespace io::extension::ping
