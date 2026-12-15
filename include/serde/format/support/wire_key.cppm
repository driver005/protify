module;

export module serde:support_wire_key;

import std;

export namespace serde::support {

/** @brief Effective wire key for a field: the override when set, else its name. */
template<class Fd>
[[nodiscard]] std::string_view wire_key()
{
    const std::string_view override_name = Fd::options.m_wire_name;
    return override_name.empty() ? Fd::name.string_view() : override_name;
}

} // namespace serde::support
