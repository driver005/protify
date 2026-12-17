export module protify:status_info;

import std;
import :aliases;

export namespace protify {

/** @brief Numeric helpers for HTTP status values. */
struct StatusInfo
{
    /**
     * @brief Numeric code for a status, for logging and comparisons.
     * @param status the status enum.
     * @return the underlying HTTP status code.
     */
    [[nodiscard]] static constexpr std::uint16_t code(Status status) noexcept
    {
        return std::to_underlying(status);
    }
};

} // namespace protify
