export module shared:byte_range_writer;

import std;

export namespace shared {

template<typename R>
concept ByteRangeWriter = std::ranges::forward_range<R> && std::ranges::output_range<R, std::byte>;

} // namespace shared
