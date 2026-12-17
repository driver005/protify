export module protify:client_options;

import std;

export namespace protify {

struct ClientOptions
{
    std::string address{"127.0.0.1"};
    std::uint16_t port{8'443};
    /// Skip peer certificate verification (self-signed development certificates).
    bool verify_peer{false};
    /// How long construction may wait for the TLS handshake to finish.
    std::chrono::milliseconds connect_timeout{std::chrono::seconds{10}};
};

} // namespace protify
