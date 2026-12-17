export module router:dispatch_route;

import std;
import interfaces;

export namespace router {

/// @brief One dispatchable (method, path) pair present in the compiled trie.
class DispatchRoute
{
public:
    interfaces::io::types::Method method{interfaces::io::types::Method::UNKNOWN};
    std::string path{};
};

} // namespace router
