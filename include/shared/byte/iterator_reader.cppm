export module shared:byte_iterator_reader;

import std;

export namespace shared {

template<typename It>
concept ByteIteratorReader = std::forward_iterator<It> &&
                             std::same_as<std::remove_const_t<std::iter_value_t<It>>, std::byte>;

} // namespace shared
