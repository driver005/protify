module;

#define UUID_SYSTEM_GENERATOR
#include <rfl.hpp>
#include <rfl/enums.hpp>
#include <simdjson.h>
#include <toml++/toml.hpp>
#include <uuid.h>

export module serde_model:named_tuple;

import std;
import serde_core;
import :field_converter;

export namespace serde {

// ─── NamedTuple builder ───────────────────────────────────────────────────────

struct NamedTupleBridge
{
    template<typename T, typename... Fds>
    static auto build(const T& object, std::tuple<Fds...> field_descriptors);
    template<typename T, typename NT, typename... Fds>
    static void apply(T& object, const NT& named_tuple, std::tuple<Fds...> field_descriptors);
};

/**
 * @brief Builds an `rfl::NamedTuple` snapshot of `object`, one named field per FieldDesc in
 * `Fds...` — each field's value goes through its FieldConverter::to_rfl first, so this is
 * the bridge between this codebase's FieldDesc reflection and rfl's own NamedTuple world.
 * @tparam T the serializable type being snapshotted.
 * @tparam Fds the FieldDesc pack describing `T`'s fields (deduced from the trailing
 * `std::tuple<Fds...>` argument, normally `Serializable<T>::fields()`).
 * @param object the instance to read field values from.
 * @return an `rfl::NamedTuple` with one named entry per field in `Fds...`.
 */
template<typename T, typename... Fds>
auto NamedTupleBridge::build(const T& object, std::tuple<Fds...> field_descriptors)
{
    // Fold over every FieldDesc: call its getter, run the result through the matching
    // FieldConverter::to_rfl, and pack it into a named rfl field — one per Fd, in order.
    return std::apply(
        [&](auto... fields)
        {
            return rfl::NamedTuple(
                rfl::make_field<decltype(fields)::name>(
                    FieldConverter<std::remove_cvref_t<
                        decltype(serde::FieldAccess::value<decltype(fields)>(object))>>::
                        to_rfl(serde::FieldAccess::value<decltype(fields)>(object))
                )...
            );
        },
        std::tuple<Fds...>{}
    );
}

/**
 * @brief The inverse of build_named_tuple — walks `named_tuple` and writes each field back
 * onto `object` via its setter, running every value through FieldConverter::from_rfl first.
 * @tparam T the serializable type being populated.
 * @tparam NT the rfl::NamedTuple type produced by a matching `build_named_tuple` call.
 * @tparam Fds the FieldDesc pack describing `T`'s fields.
 * @param object the instance to write field values onto, mutated in place.
 * @param named_tuple the NamedTuple to read field values from.
 */
template<typename T, typename NT, typename... Fds>
void NamedTupleBridge::apply(T& object, const NT& named_tuple, std::tuple<Fds...> field_descriptors)
{
    // The inverse fold: pull each named field back out of the tuple, run it through
    // FieldConverter::from_rfl, and write it onto `object` via that field's setter.
    std::apply(
        [&](auto... fields)
        {
            (serde::FieldAccess::set<decltype(fields)>(
                 object,
                 FieldConverter<typename decltype(fields)::ValueType>::from_rfl(
                     rfl::get<decltype(fields)::name>(named_tuple)
                 )
             ),
             ...);
        },
        std::tuple<Fds...>{}
    );
}

} // namespace serde
