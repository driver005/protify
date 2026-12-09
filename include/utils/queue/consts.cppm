export module utils_queue_consts;

import std;

/** @brief Elements per page. Power of two so the index mask is cheap. */
export inline constexpr std::size_t BLOCK_SIZE = 64;

/** @brief Refcount bits; the top bit means "wants to be on the list". */
export inline constexpr std::size_t REFS_MASK = ~static_cast<std::size_t>(0) >> 1;

/** @brief The top refcount bit used by AtomicList. */
export inline constexpr std::size_t SHOULD_BE_ON_LIST = ~REFS_MASK;
