export module shared:byte_range_reader;

import std;

export namespace shared {

template<typename R>
concept ByteRangeReader =
    std::ranges::forward_range<R> && std::same_as<std::ranges::range_value_t<R>, std::byte>;

} // namespace shared
