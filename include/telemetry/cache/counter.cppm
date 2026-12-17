export module cache:counter;

import std;
import interfaces;

export namespace telemetry {

/** @brief Cached counter instruments for one Telemetry service. */
class CounterCache
{
public:
    std::mutex mutex;
    std::unordered_map<std::string, std::vector<std::shared_ptr<interfaces::ICounter>>> entries;
};

} // namespace telemetry
