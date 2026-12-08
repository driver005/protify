#include <gtest/gtest.h>

import interfaces;

using namespace interfaces;
using namespace interfaces::io;
using interfaces::io::types::Token;

TEST(HeaderFieldDynamic, CtorStoresNameAndValue)
{
    HeaderField<false> field{"content-type", "application/json"};

    EXPECT_EQ(field.get_name(), "content-type");
    EXPECT_EQ(field.get_value(), "application/json");
}

TEST(HeaderFieldDynamic, CtorThrowsOnEmptyName)
{
    auto construct = []
    {
        HeaderField<false> field{"", "value"};
        (void) field;
    };

    EXPECT_THROW(construct(), std::runtime_error);
}

TEST(HeaderFieldDynamic, IsEmptyReflectsBlankValue)
{
    HeaderField<false> blank{"x-custom", ""};
    HeaderField<false> filled{"x-custom", "yes"};

    EXPECT_TRUE(blank.is_empty());
    EXPECT_FALSE(filled.is_empty());
}

TEST(HeaderFieldDynamic, SizeAddsNameValueAndOverhead)
{
    HeaderField<false> field{"host", "example.com"};

    EXPECT_EQ(
        field.size(),
        field.get_name().size() + field.get_value().size() + consts::ENTRY_OVERHEAD
    );
}

TEST(HeaderFieldDynamic, SetNameAndValueOverwriteInPlace)
{
    HeaderField<false> field{"host", "example.com"};
    field.set_name("x-host");
    field.set_value("other.example.com");

    EXPECT_EQ(field.get_name(), "x-host");
    EXPECT_EQ(field.get_value(), "other.example.com");
}

TEST(HeaderFieldDynamic, SetNameThrowsOnEmptyName)
{
    HeaderField<false> field{"host", "example.com"};

    EXPECT_THROW(field.set_name(""), std::runtime_error);
}

TEST(HeaderFieldDynamic, EqualityRequiresNameAndValue)
{
    HeaderField<false> lhs{"host", "example.com"};
    HeaderField<false> same{"host", "example.com"};
    HeaderField<false> diff_value{"host", "other.com"};
    HeaderField<false> diff_name{"x-host", "example.com"};

    EXPECT_TRUE(lhs == same);
    EXPECT_FALSE(lhs == diff_value);
    EXPECT_FALSE(lhs == diff_name);
}

TEST(HeaderFieldStatic, CtorStoresInternedTokenAndValue)
{
    HeaderField<true> field{Token::HOST, "example.com"};

    EXPECT_EQ(field.get_name(), Token::HOST);
    EXPECT_EQ(field.get_value(), "example.com");
}

TEST(HeaderFieldStatic, SizeUsesTokenSize)
{
    HeaderField<true> field{Token::HOST, "example.com"};

    EXPECT_EQ(field.size(), sizeof(Token) + field.get_value().size() + consts::ENTRY_OVERHEAD);
}
