module;

#include <rfl/to_generic.hpp>

export module serde:support_append_field;

import std;
import serde_core;
import serde_model;
import :serde_facade;
import :support_field_filter;
import :support_wire_key;

export namespace serde::support {

/** @brief Appends one selected field to the wire object. */
template<class Fd, class T>
void append_field(
    serde::Value::Object& document,
    const T& object,
    const FieldFilter& wanted,
    std::optional<WireOp> op
)
{
    if (!wanted(Fd::name.string_view())) {
        return;
    }
    if (op.has_value() && !serde::WireOps::enabled<Fd>(*op)) {
        return;
    }
    // Keep normalize -> FieldConverter -> rfl::to_generic in one full-expression:
    // getters may return temporaries.
    auto converted =
        FieldConverter<std::remove_cvref_t<decltype(serde::FieldAccess::value<Fd>(object))>>::
            to_rfl(serde::FieldAccess::value<Fd>(object));
    document.insert(std::string{wire_key<Fd>()}, serde::Value{rfl::to_generic(converted)});
}

} // namespace serde::support
