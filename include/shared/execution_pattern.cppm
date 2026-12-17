export module shared:execution_pattern;

import std;

export namespace shared {

class HandlerBase;

template<typename T, typename... Args>
concept ExecutionPattern = requires(HandlerBase& handler, Args&&... args) {
    { T::install(handler, std::forward<Args>(args)...) };
};

} // namespace shared
