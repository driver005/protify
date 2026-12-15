module;

export module serde_core:field_serializable;

import std;
import :metadata_builder;

export namespace serde {

template<typename T>
class Serializable;

/** @brief Serialization source for any model declaring `field_metadata()` and `table_name()`. */
template<typename T>
class Serializable
{
public:
    [[nodiscard]] static constexpr auto fields()
        requires requires { T::field_metadata(); }
    {
        return MetadataBuilder::generated_fields<T>();
    }

    [[nodiscard]] static constexpr std::string_view table_name()
        requires requires { T::table_name(); }
    {
        return T::table_name();
    }
};

template<typename T>
concept ISerializable = requires {
    { Serializable<T>::fields() };
};

template<typename T>
concept IConnectable = ISerializable<T> && requires {
    { Serializable<T>::table_name() } -> std::convertible_to<std::string_view>;
};

} // namespace serde
