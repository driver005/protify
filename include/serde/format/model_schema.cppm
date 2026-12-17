module;

export module serde:model_schema;

import std;
import serde_core;

export namespace serde {

/** @brief Compile-time schema for one serializable model type. */
template<class T>
class ModelSchema
{
public:
    static constexpr std::string_view content_type = json_content_type;
    using fields_type = decltype(serde::Serializable<T>::fields());

    /** @brief Number of declared fields on the model. */
    [[nodiscard]] static constexpr std::size_t field_count()
    {
        return std::tuple_size_v<fields_type>;
    }

    /** @brief Name of the field flagged as the primary key. */
    [[nodiscard]] static constexpr std::string_view pk_column_name()
    {
        std::string_view result;
        std::apply(
            [&](const auto&... field)
            {
                ((field.options.m_db.m_primary_key ? (result = field.name.string_view())
                                                   : std::string_view{}),
                 ...);
            },
            serde::Serializable<T>::fields()
        );
        return result;
    }
};

} // namespace serde
