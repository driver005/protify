#include <gtest/gtest.h>

import std;
import io_layer_http2;
import io_types;
import io_buffering;
import shared;
import error;
import interfaces;
import io_base_compressions;

namespace io::layer::http2::tests {


TEST(HttpRequest, starts_with_no_headers_and_an_empty_body)
{
        HttpRequest req{5};
        EXPECT_TRUE((req.get_headers().empty()));
        EXPECT_TRUE((req.get_body().empty()));
    
}

TEST(HttpRequest, set_header_find_header_round_trip_via_the_Token_overload)
{
        HttpRequest req{1};
        req.set_header(interfaces::io::types::Token::METHOD, "GET");
        req.set_header(interfaces::io::types::Token::PATH, "/tasks");

        EXPECT_TRUE((req.get_method() == "GET"));
        EXPECT_TRUE((req.get_path() == "/tasks"));
    
}

TEST(HttpRequest, set_header_find_header_round_trip_via_a_string_name_that_tokenizes)
{
        HttpRequest req{1};
        req.set_header(std::string_view{":method"}, "POST");
        EXPECT_TRUE((req.get_method() == "POST"));
    
}

TEST(HttpRequest, an_unrecognized_name_with_a_non_empty_value_lands_in_the_dynamic_map)
{
        HttpRequest req{1};
        req.set_header(std::string_view{"x-custom"}, "value1");
        EXPECT_TRUE((req.find_header(std::string_view{"x-custom"}) == "value1"));
    
}

TEST(HttpRequest, an_empty_header_name_throws_invalid_argument)
{
        HttpRequest req{1};
        EXPECT_THROW(([&]
                {
                    req.set_header(std::string_view{}, "v");
                }()), std::invalid_argument);
    
}

TEST(HttpRequest, Token_NONE_throws_invalid_argument)
{
        HttpRequest req{1};
        EXPECT_THROW(([&]
                {
                    req.set_header(interfaces::io::types::Token::NONE, "v");
                }()), std::invalid_argument);
    
}

TEST(HttpRequest, COOKIE_set_via_the_direct_Token_overload_always_overwrites_no_name_to_tokenize_with)
{
        HttpRequest req{1};
        req.set_header(interfaces::io::types::Token::COOKIE, "a=1");
        req.set_header(interfaces::io::types::Token::COOKIE, "b=2");
        EXPECT_TRUE((req.find_header(interfaces::io::types::Token::COOKIE) == "b=2"));
    
}

TEST(HttpRequest, COOKIE_set_via_the_string_name_path_concatenates_with_an_RFC_mandated_separator)
{
        HttpRequest req{1};
        req.set_header(std::string_view{"cookie"}, "a=1");
        req.set_header(std::string_view{"cookie"}, "b=2");
        EXPECT_TRUE((req.find_header(interfaces::io::types::Token::COOKIE) == "a=1; b=2"));
    
}

TEST(HttpRequest, remove_header_clears_a_known_token_slot)
{
        HttpRequest req{1};
        req.set_header(interfaces::io::types::Token::METHOD, "GET");
        req.remove_header(interfaces::io::types::Token::METHOD);
        EXPECT_TRUE((req.get_method().empty()));
    
}

TEST(HttpRequest, remove_header_clears_a_dynamic_unrecognized_name_entry)
{
        HttpRequest req{1};
        req.set_header(std::string_view{"x-custom"}, "value1");
        req.remove_header(std::string_view{"x-custom"});
        EXPECT_TRUE((req.find_header(std::string_view{"x-custom"}).empty()));
    
}

TEST(HttpRequest, set_body_get_body_round_trip_a_non_empty_body)
{
        HttpRequest req{1};
        std::vector<std::byte> body{std::byte{1}, std::byte{2}, std::byte{3}};
        req.set_body(std::move(body));
        EXPECT_TRUE((req.get_body().size() == 3));
    
}

TEST(HttpRequest, set_body_with_an_empty_vector_leaves_the_body_untouched)
{
        HttpRequest req{1};
        req.set_body({});
        EXPECT_TRUE((req.get_body().empty()));
    
}

TEST(HttpRequest, get_size_accounts_for_at_least_the_mandatory_empty_body_DATA_frame)
{
        HttpRequest req{1};
        req.set_header(interfaces::io::types::Token::METHOD, "GET");
        EXPECT_TRUE((req.get_size(16'384) > 0));
    
}

TEST(HttpRequest, get_headers_collects_both_static_and_dynamic_entries)
{
        HttpRequest req{1};
        req.set_header(interfaces::io::types::Token::METHOD, "GET");
        req.set_header(std::string_view{"x-custom"}, "value1");
        EXPECT_TRUE((req.get_headers().size() == 2));
    
}

} // namespace io::layer::http2::tests
