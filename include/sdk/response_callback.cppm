export module protify:response_callback;

import std;
import :response_data;

export namespace protify {

/**
 * @brief Client callback: exactly one call per request, on a contract worker thread.
 * @warning Do not block inside it; blocking a worker stalls unrelated I/O on the pool.
 */
using ResponseCallback = std::function<void(std::expected<ResponseData, std::string>)>;

} // namespace protify
