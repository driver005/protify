export module io_base_engine:backend;

import std;
import :types;

export namespace io::base::engine {

template<typename Backend>
concept AsyncSocketBackend = requires(
    Backend backend,
    std::span<std::byte> rx,
    std::span<const std::byte> tx,
    std::uint64_t user_data
) {
    { backend.submit_recv(rx, user_data) } -> std::same_as<IoResult<void>>;
    { backend.submit_send(tx, user_data) } -> std::same_as<IoResult<void>>;
    { backend.close() } -> std::same_as<void>;
    { backend.is_open() } -> std::convertible_to<bool>;
};

} // namespace io::base::engine
