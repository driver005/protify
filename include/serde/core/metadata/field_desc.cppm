module;

#define UUID_SYSTEM_GENERATOR
#include <rfl.hpp>

export module serde_core:metadata_field_desc;

import std;
import :metadata_types;
import :metadata_field_options;

export namespace serde {

/** @brief Default encode normalizer: leaves the stored value untouched. */
class identity_normalizer
{
public:
    template<typename T>
    [[nodiscard]] constexpr T&& operator()(T&& value) const noexcept
    {
        return std::forward<T>(value);
    }
};

/** @brief A pre-rendered JSON fragment, emitted verbatim by the wire converter. */
class RawJson
{
public:
    std::string json{};
};

/** @brief Getter/setter descriptor for one model field. */
template<
    rfl::internal::StringLiteral Name,
    auto Getter,
    auto Setter,
    FieldOptions Opts = FieldOptions{},
    auto Normalize = identity_normalizer{}>
class FieldDesc
{
public:
    static constexpr auto name = Name;
    static constexpr auto getter = Getter;
    static constexpr auto setter = Setter;
    static constexpr FieldOptions options = Opts;
    static constexpr auto normalize = Normalize;
    using ClassType = MFPTraits<decltype(Getter)>::class_t;
    using ValueType = MFPTraits<decltype(Getter)>::value_t;
};

/** @brief Reflection descriptor for a public data member. */
template<
    rfl::internal::StringLiteral Name,
    auto MemberPtr,
    FieldOptions Opts = FieldOptions{},
    auto Normalize = identity_normalizer{}>
class DataFieldDesc
{
public:
    static constexpr auto name = Name;
    static constexpr auto member = MemberPtr;
    static constexpr FieldOptions options = Opts;
    static constexpr auto normalize = Normalize;
    using ClassType = MFPTraits<decltype(MemberPtr)>::class_t;
    using ValueType = MFPTraits<decltype(MemberPtr)>::value_t;
};

/** @brief One row of a model-declared `field_metadata()` tuple. */
template<
    rfl::internal::StringLiteral Name,
    auto MemberPtr,
    FieldOptions Opts = FieldOptions{},
    auto Normalize = identity_normalizer{}>
class FieldMeta
{
public:
    using Descriptor = DataFieldDesc<Name, MemberPtr, Opts, Normalize>;
    static constexpr auto descriptor = Descriptor{};
    static constexpr auto name = Name;
    static constexpr auto member = MemberPtr;
    static constexpr FieldOptions options = Opts;
    using ClassType = typename Descriptor::ClassType;
    using ValueType = typename Descriptor::ValueType;
};

} // namespace serde
