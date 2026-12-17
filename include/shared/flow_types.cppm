export module shared:flow_types;

import std;
import io_buffering;

export namespace shared {

using ReadCallback = std::move_only_function<void(::io::buffering::BufferReader&)>;
using SendCallback = std::move_only_function<void(::io::buffering::BufferNode&&)>;
using CloseCallback = std::move_only_function<void()>;
using ErrorCallback = std::move_only_function<void(int, int)>;
using CompletionCallback = std::move_only_function<void(int)>;
using QueryReadFn = std::move_only_function<void(std::string_view)>;

} // namespace shared
