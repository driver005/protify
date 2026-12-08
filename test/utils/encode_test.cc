#include <gtest/gtest.h>

import std;
import utils_encode;

using namespace utils::encode;

TEST(UrlEncode, UnreservedCharactersPassThrough)
{
    EXPECT_EQ(url_encode(std::string_view{"abcXYZ019-._~"}), "abcXYZ019-._~");
}

TEST(UrlEncode, ReservedCharactersGetUppercasePercentEscapes)
{
    EXPECT_EQ(url_encode(std::string_view{"a b/c"}), "a%20b%2Fc");
}

TEST(UrlEncode, EmptyRangeYieldsEmptyString)
{
    EXPECT_TRUE(url_encode(std::string_view{""}).empty());
}

TEST(Base64Encode, MatchesRfc4648TestVectors)
{
    EXPECT_TRUE(base64_encode(std::string_view{""}).empty());
    EXPECT_EQ(base64_encode(std::string_view{"f"}), "Zg==");
    EXPECT_EQ(base64_encode(std::string_view{"fo"}), "Zm8=");
    EXPECT_EQ(base64_encode(std::string_view{"foo"}), "Zm9v");
    EXPECT_EQ(base64_encode(std::string_view{"foob"}), "Zm9vYg==");
    EXPECT_EQ(base64_encode(std::string_view{"fooba"}), "Zm9vYmE=");
    EXPECT_EQ(base64_encode(std::string_view{"foobar"}), "Zm9vYmFy");
}

TEST(Base64Encode, OutputLengthIsMultipleOfFour)
{
    EXPECT_EQ(base64_encode(std::string_view{"x"}).size() % 4, 0);
    EXPECT_EQ(base64_encode(std::string_view{"xy"}).size() % 4, 0);
    EXPECT_EQ(base64_encode(std::string_view{"xyz"}).size() % 4, 0);
}
