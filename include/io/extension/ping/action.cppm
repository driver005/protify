export module io_extension_ping:action;

import std;
import :action_kind;
export namespace io::extension::ping {

class Action
{
public:
    ActionKind m_kind;
    std::vector<std::byte> m_payload; ///< valid when kind == SEND_PING
};

} // namespace io::extension::ping
