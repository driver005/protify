module;

export module serde:support_has_validate;

import std;

export namespace serde::support {

/** @brief Detects a model-owned `validate()` returning something bool-testable. */
template<class T>
concept IHasValidate = requires(const T& value) {
    { value.validate() } -> std::convertible_to<bool>;
};

} // namespace serde::support
