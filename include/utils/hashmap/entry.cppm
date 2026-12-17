module;

#include <immintrin.h>

export module hashmap:entry;

import std;

export namespace hashmap::swiss {

template<typename K, typename V>
class Entry
{
public:
    /**
     * @brief Builds an entry from a key/value pair, moving both in.
     * @param key_arg the key to store.
     * @param value_arg the value to store.
     */
    Entry(K key_arg, V value_arg) :
        m_key(std::move(key_arg)),
        m_value(std::move(value_arg))
    {
    }

    /**
     * @brief Gets the key.
     * @return a mutable reference to the stored key.
     */
    K& key()
    {
        return m_key;
    }

    /**
     * @brief Const overload of `key()`.
     * @return a read-only reference to the stored key.
     */
    [[nodiscard]] const K& key() const
    {
        return m_key;
    }

    /**
     * @brief Gets the value.
     * @return a mutable reference to the stored value.
     */
    V& value()
    {
        return m_value;
    }

    /**
     * @brief Const overload of `value()`.
     * @return a read-only reference to the stored value.
     */
    [[nodiscard]] const V& value() const
    {
        return m_value;
    }

    // NOTE: used by compiler-generated get<I> for structured bindings, not intended for direct use.
    /**
     * @brief Structured-bindings hook: `I == 0` is the key, anything else the value.
     * @tparam I the tuple-like index (0 for key, 1 for value).
     * @return a mutable reference to the key or value depending on `I`.
     */
    template<std::size_t I>
    auto& get()
    {
        if constexpr (I == 0) {
            return m_key;
        } else {
            return m_value;
        }
    }

    // NOTE: used by compiler-generated get<I> for structured bindings, not intended for direct use.
    /**
     * @brief Const overload of the structured-bindings `get<I>()` hook.
     * @tparam I the tuple-like index (0 for key, 1 for value).
     * @return a read-only reference to the key or value depending on `I`.
     */
    template<std::size_t I>
    const auto& get() const
    {
        if constexpr (I == 0) {
            return m_key;
        } else {
            return m_value;
        }
    }

private:
    K m_key;
    V m_value;
};

// NOTE: used by compiler-generated get<I> for structured bindings, not intended for direct use.
/**
 * @brief ADL hook backing the tuple-like protocol for `Entry`; forwards to the member.
 * @tparam I the tuple-like index (0 for key, 1 for value).
 * @tparam K the entry's key type.
 * @tparam V the entry's value type.
 * @param entry the entry to pull from.
 * @return a mutable reference to the key or value depending on `I`.
 */
template<std::size_t I, typename K, typename V>
auto& get(Entry<K, V>& entry)
{
    return entry.template get<I>();
}

// NOTE: used by compiler-generated get<I> for structured bindings, not intended for direct use.
/**
 * @brief Const overload of the free `get<I>()`, same forwarding deal.
 * @tparam I the tuple-like index (0 for key, 1 for value).
 * @tparam K the entry's key type.
 * @tparam V the entry's value type.
 * @param entry the entry to pull from.
 * @return a read-only reference to the key or value depending on `I`.
 */
template<std::size_t I, typename K, typename V>
const auto& get(const Entry<K, V>& entry)
{
    return entry.template get<I>();
}

} // namespace hashmap::swiss

namespace std {

// FIXME(clang-tidy): bugprone-std-namespace-modification — this reopens `namespace std` to
// explicitly specialize `tuple_size`/`tuple_element` for a program-defined type, which is
// exactly the pattern [namespace.std] carves out as permitted (explicit specialization of a
// standard library template for a user-defined type). There's no safe alternative that still
// enables structured bindings on `hashmap::swiss::Entry`, so this is left as-is.
// NOTE: this tells the compiler the size to use structured bindings
export template<typename K, typename V>
class tuple_size<hashmap::swiss::Entry<K, V>> : public std::integral_constant<std::size_t, 2>
{}; // NOLINT(bugprone-std-namespace-modification) — required tuple_size specialization for
    // structured bindings, permitted under [namespace.std]

// FIXME(clang-tidy): bugprone-std-namespace-modification — same rationale as tuple_size above.
// NOTE: this tells the compiler the types to use for structured bindings
export template<std::size_t I, typename K, typename V>
class tuple_element<I, hashmap::swiss::Entry<K, V>>
{
public: // NOLINT(bugprone-std-namespace-modification) — required tuple_element specialization for
        // structured bindings, permitted under [namespace.std]
    // Simple swith at compile time via std::conditional_t to return the correct type based on the
    // index I
    using type = std::conditional_t<I == 0, K, V>;
};

} // namespace std
