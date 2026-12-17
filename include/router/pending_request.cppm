export module router:pending_request;

import std;
import interfaces;

export namespace router {

class PendingRequest
{
public:
    interfaces::io::IRequest* req{nullptr};
    interfaces::io::IResponse* res{nullptr};
    std::function<void()> send;
};

} // namespace router
