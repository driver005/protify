export module protify:server_options;

import std;

export namespace protify {

struct ServerOptions
{
    std::string address{"127.0.0.1"};
    std::uint16_t port{8'443};
    /// PEM certificate path. Empty means the transport's generated `./server.crt`.
    std::string cert{};
    /// PEM private key path. Empty means the transport's generated `./server.key`.
    std::string key{};
    /// Worker thread count. Zero means `std::thread::hardware_concurrency()`.
    std::size_t threads{0};
};

} // namespace protify
