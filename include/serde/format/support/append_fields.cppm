module;

export module serde:support_append_fields;

import std;
import serde_core;
import :support_append_field;
import :support_field_filter;

export namespace serde::support {

/** @brief Appends every field selected by `fields` and `op` to the wire object. */
template<class T>
void append_fields(
    serde::Value::Object& document,
    const T& object,
    std::span<const std::string_view> fields,
    std::optional<WireOp> op
)
{
    const FieldFilter wanted{fields};
    std::apply(
        [&](const auto&... field)
        {
            (append_field<std::remove_cvref_t<decltype(field)>>(document, object, wanted, op), ...);
        },
        serde::Serializable<T>::fields()
    );
}

} // namespace serde::support
