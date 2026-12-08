#include <gtest/gtest.h>

#include <rfl/json.hpp>

import std;
import interfaces;
import io_layer_http2;
import serde;

namespace serde::test_support {

// Minimal ISerdeFormat fixture — real JSON round-trip via rfl::json, no plugin machinery.
class MockJsonFormat final : public interfaces::ISerdeFormat
{
public:
    [[nodiscard]] std::string_view content_type() const noexcept override
    {
        return "application/json";
    }

    [[nodiscard]] std::string_view format_name() const noexcept override
    {
        return "mock-json";
    }

    [[nodiscard]] std::expected<std::string, std::string>
    encode(const rfl::Generic& value) const override
    {
        return rfl::json::write(value);
    }

    [[nodiscard]] std::expected<rfl::Generic, std::string>
    decode(std::string_view data) const override
    {
        auto result = rfl::json::read<rfl::Generic>(data);
        if (!result) {
            return std::unexpected{result.error().what()};
        }
        return *result;
    }
};

} // namespace serde::test_support

TEST(ContentNegotiationMiddleware, RejectsUnregisteredContentTypeAs415)
{
    serde::SerdeFormatRegistry::set_active(nullptr);

    io::layer::http2::HttpRequest req{1};
    io::layer::http2::HttpResponse res{1};
    req.set_header("content-type", "application/json");
    std::vector<std::byte> body{std::byte{1}};
    req.set_body(std::move(body));

    bool next_called = false;
    bool send_called = false;
    serde::content_negotiation_middleware(
        req,
        res,
        [&](interfaces::io::IRequest&, interfaces::io::IResponse&, std::function<void()>) noexcept
        {
            next_called = true;
        },
        [&]
        {
            send_called = true;
        }
    );

    EXPECT_FALSE(next_called);
    EXPECT_TRUE(send_called);
    EXPECT_EQ(res.get_status(), interfaces::io::types::Status::UNSUPPORTED_MEDIA_TYPE);
}

TEST(ContentNegotiationMiddleware, RejectsUnregisteredAcceptAs406)
{
    serde::SerdeFormatRegistry registry;
    registry.add_format(std::make_shared<serde::test_support::MockJsonFormat>());
    serde::SerdeFormatRegistry::set_active(&registry);

    io::layer::http2::HttpRequest req{1};
    io::layer::http2::HttpResponse res{1};
    req.set_header("accept", "application/toml");

    bool next_called = false;
    bool send_called = false;
    serde::content_negotiation_middleware(
        req,
        res,
        [&](interfaces::io::IRequest&, interfaces::io::IResponse&, std::function<void()>) noexcept
        {
            next_called = true;
        },
        [&]
        {
            send_called = true;
        }
    );

    EXPECT_FALSE(next_called);
    EXPECT_TRUE(send_called);
    EXPECT_EQ(res.get_status(), interfaces::io::types::Status::NOT_ACCEPTABLE);

    serde::SerdeFormatRegistry::set_active(nullptr);
}

TEST(ContentNegotiationMiddleware, CallsNextWhenBodylessRequestHasRegisteredAccept)
{
    serde::SerdeFormatRegistry registry;
    registry.add_format(std::make_shared<serde::test_support::MockJsonFormat>());
    serde::SerdeFormatRegistry::set_active(&registry);

    io::layer::http2::HttpRequest req{1};
    io::layer::http2::HttpResponse res{1};
    req.set_header("accept", "application/json");

    bool next_called = false;
    serde::content_negotiation_middleware(
        req,
        res,
        [&](interfaces::io::IRequest&, interfaces::io::IResponse&, std::function<void()>) noexcept
        {
            next_called = true;
        },
        [] {}
    );

    EXPECT_TRUE(next_called);

    serde::SerdeFormatRegistry::set_active(nullptr);
}
