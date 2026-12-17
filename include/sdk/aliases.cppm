export module protify:aliases;

import std;
import interfaces;

export namespace protify {

using Method = interfaces::io::types::Method;
using Status = interfaces::io::types::Status;
using Token = interfaces::io::types::Token;
using Header = std::pair<std::string, std::string>;

} // namespace protify
