module;

export module serde:error_serializable;

import std;
import serde_core;
import serde_types;

template<>
class serde::Serializable<error::AppError>
{
public:
    static constexpr auto fields()
    {
        return std::tuple{
            serde::FieldDesc<
                "error",
                &error::AppError::get_kind_name,
                &error::AppError::set_kind_name,
                serde::FieldOptions{}>{},
            serde::FieldDesc<
                "message",
                &error::AppError::get_message,
                &error::AppError::set_message,
                serde::FieldOptions{}>{}
        };
    }

    static constexpr std::string_view table_name()
    {
        return "app_error";
    }
};
