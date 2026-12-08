#include <gtest/gtest.h>

import interfaces;

using namespace interfaces::io::types;

TEST(StatusInfo, Code)
{
    EXPECT_EQ(StatusInfo::code(Status::OK), 200);
    EXPECT_EQ(StatusInfo::code(Status::NOT_FOUND), 404);
    EXPECT_EQ(StatusInfo::code(Status::INTERNAL_SERVER_ERROR), 500);
}

TEST(MethodCodec, ToString)
{
    EXPECT_EQ(MethodCodec::to_string(Method::GET), "GET");
    EXPECT_EQ(MethodCodec::to_string(Method::HEAD), "HEAD");
    EXPECT_EQ(MethodCodec::to_string(Method::POST), "POST");
    EXPECT_EQ(MethodCodec::to_string(Method::PUT), "PUT");
    EXPECT_EQ(MethodCodec::to_string(Method::DELETE), "DELETE");
    EXPECT_EQ(MethodCodec::to_string(Method::PATCH), "PATCH");
    EXPECT_EQ(MethodCodec::to_string(Method::CONNECT), "CONNECT");
    EXPECT_EQ(MethodCodec::to_string(Method::OPTIONS), "OPTIONS");
    EXPECT_EQ(MethodCodec::to_string(Method::TRACE), "TRACE");
    EXPECT_TRUE(MethodCodec::to_string(Method::UNKNOWN).empty());
}

TEST(MethodCodec, Parse)
{
    EXPECT_EQ(MethodCodec::parse("GET"), Method::GET);
    EXPECT_EQ(MethodCodec::parse("HEAD"), Method::HEAD);
    EXPECT_EQ(MethodCodec::parse("POST"), Method::POST);
    EXPECT_EQ(MethodCodec::parse("PUT"), Method::PUT);
    EXPECT_EQ(MethodCodec::parse("DELETE"), Method::DELETE);
    EXPECT_EQ(MethodCodec::parse("PATCH"), Method::PATCH);
    EXPECT_EQ(MethodCodec::parse("CONNECT"), Method::CONNECT);
    EXPECT_EQ(MethodCodec::parse("OPTIONS"), Method::OPTIONS);
    EXPECT_EQ(MethodCodec::parse("TRACE"), Method::TRACE);
    EXPECT_EQ(MethodCodec::parse(""), Method::UNKNOWN);
    EXPECT_EQ(MethodCodec::parse("get"), Method::UNKNOWN);
    EXPECT_EQ(MethodCodec::parse("PUTT"), Method::UNKNOWN);
    EXPECT_EQ(MethodCodec::parse("POS"), Method::UNKNOWN);
}

TEST(MethodCodec, RoundTrip)
{
    for (auto method:
         {Method::GET,
          Method::HEAD,
          Method::POST,
          Method::PUT,
          Method::DELETE,
          Method::PATCH,
          Method::CONNECT,
          Method::OPTIONS,
          Method::TRACE}) {
        EXPECT_EQ(MethodCodec::parse(MethodCodec::to_string(method)), method);
    }
}

TEST(TokenCodec, Lookup)
{
    EXPECT_EQ(TokenCodec::lookup(":authority"), Token::AUTHORITY);
    EXPECT_EQ(TokenCodec::lookup(":method"), Token::METHOD);
    EXPECT_EQ(TokenCodec::lookup(":path"), Token::PATH);
    EXPECT_EQ(TokenCodec::lookup(":scheme"), Token::SCHEME);
    EXPECT_EQ(TokenCodec::lookup(":status"), Token::STATUS);
    EXPECT_EQ(TokenCodec::lookup("content-type"), Token::CONTENT_TYPE);
    EXPECT_EQ(TokenCodec::lookup("content-length"), Token::CONTENT_LENGTH);
    EXPECT_EQ(TokenCodec::lookup("cookie"), Token::COOKIE);
    EXPECT_EQ(TokenCodec::lookup("set-cookie"), Token::SET_COOKIE);
    EXPECT_EQ(
        TokenCodec::lookup("access-control-allow-credentials"),
        Token::ACCESS_CONTROL_ALLOW_CREDENTIALS
    );
    EXPECT_EQ(TokenCodec::lookup(""), std::nullopt);
    EXPECT_EQ(TokenCodec::lookup("not-a-real-header"), std::nullopt);
    EXPECT_EQ(TokenCodec::lookup("zzzz"), std::nullopt);
}

TEST(TokenCodec, RoundTrip)
{
    for (auto token:
         {Token::AUTHORITY,
          Token::METHOD,
          Token::PATH,
          Token::SCHEME,
          Token::STATUS,
          Token::CONTENT_TYPE,
          Token::CONTENT_LENGTH,
          Token::COOKIE,
          Token::SET_COOKIE,
          Token::USER_AGENT,
          Token::HOST,
          Token::VIA,
          Token::AGE}) {
        EXPECT_EQ(TokenCodec::lookup(TokenCodec::to_string(token)), token);
    }
}

TEST(TokenCodec, ToString)
{
    EXPECT_EQ(TokenCodec::to_string(Token::CONTENT_TYPE), "content-type");
    EXPECT_EQ(TokenCodec::to_string(Token::PATH), ":path");
    EXPECT_TRUE(TokenCodec::to_string(Token::NONE).empty());
}
