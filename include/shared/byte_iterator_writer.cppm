export module shared:byte_iterator_writer;

import std;

export namespace shared {

template<typename It>
concept ByteIteratorWriter = std::forward_iterator<It> && std::output_iterator<It, std::byte>;

} // namespace shared
