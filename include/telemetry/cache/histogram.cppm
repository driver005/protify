export module cache:histogram;

import std;
import interfaces;

export namespace telemetry {

/** @brief Cached histogram instruments for one Telemetry service. */
class HistogramCache
{
public:
    std::mutex mutex;
    std::unordered_map<std::string, std::vector<std::shared_ptr<interfaces::IHistogram>>> entries;
};

} // namespace telemetry
