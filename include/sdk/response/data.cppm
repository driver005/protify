export module protify:response_data;

import std;
import :aliases;

export namespace protify {

/**
 * @brief A fully copied HTTP response delivered to a client callback.
 * @note The protocol layer owns the live `IResponse` only during dispatch.
 * @note Everything is copied out first, so this is safe to keep or move across threads.
 */
struct ResponseData
{
    std::uint32_t stream_id{0};
    Status status{Status::OK};
    std::vector<Header> headers{};
    std::string body{};

    /**
     * @brief Looks up a header value by name, case-sensitive like the wire form.
     * @param name the header name to look up.
     * @return the value, or an empty view when the header is absent.
     */
    [[nodiscard]] std::string_view header(std::string_view name) const noexcept
    {
        for (const auto& [key, value]: headers) {
            if (key == name) {
                return value;
            }
        }
        return {};
    }
};

} // namespace protify
