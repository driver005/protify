module;

export module serde_core:field_access;

import std;

export namespace serde {

/** @brief True for descriptors backed by a public data-member pointer. */
template<typename Fd>
concept IDataFieldDesc = requires {
    Fd::member;
    typename Fd::ValueType;
};

/** @brief Either legacy getter/setter FieldDesc or data-member DataFieldDesc. */
template<typename Fd>
concept IFieldDescriptor = requires {
    Fd::name;
    Fd::options;
    Fd::normalize;
    typename Fd::ClassType;
    typename Fd::ValueType;
} && (IDataFieldDesc<Fd> || requires {
                               Fd::getter;
                               Fd::setter;
                           });

/** @brief Reads and writes one described field through its concrete descriptor. */
template<IFieldDescriptor Fd>
class FieldAccess
{
public:
    /** @brief Reads (and normalizes) the field from `object`. */
    template<typename T>
    [[nodiscard]] constexpr decltype(auto) value(const T& object) const
    {
        if constexpr (IDataFieldDesc<Fd>) {
            return Fd::normalize(object.*Fd::member);
        } else {
            return Fd::normalize((object.*Fd::getter)());
        }
    }

    /** @brief Writes the field on `object`. */
    template<typename T, typename V>
    constexpr void set(T& object, V&& value) const
    {
        if constexpr (IDataFieldDesc<Fd>) {
            object.*Fd::member = std::forward<V>(value);
        } else {
            (object.*Fd::setter)(std::forward<V>(value));
        }
    }
};

} // namespace serde
