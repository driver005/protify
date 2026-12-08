#include <gtest/gtest.h>

#define UUID_SYSTEM_GENERATOR
#include <uuid.h>

import std;
import serde;

namespace serde::test_support {

// Minimal IConnectable fixture for ModelInfo::pk_column_name<T>() — one field, flagged as the PK.
class CoreTestRecord
{
public:
    CoreTestRecord() = default;

    void set_id(std::string id)
    {
        m_id = std::move(id);
    }

    [[nodiscard]] const std::string& get_id() const noexcept
    {
        return m_id;
    }

private:
    std::string m_id;
};

// Minimal metadata-only fixture for MetadataBuilder::generated_fields<T>() and data-member
// descriptors.
class GeneratedTestRecord
{
public:
    std::string code{};
    std::int64_t count{};

    static constexpr auto field_metadata()
    {
        return std::tuple{
            FieldMeta<"code", &GeneratedTestRecord::code, FieldOptions::init().required()>{},
            FieldMeta<
                "count",
                &GeneratedTestRecord::count,
                FieldOptions::init().only({WireOp::create, WireOp::read})>{},
        };
    }
};

} // namespace serde::test_support

template<>
class serde::Serializable<serde::test_support::CoreTestRecord>
{
public:
    static constexpr auto fields()
    {
        return std::tuple{
            serde::FieldDesc<
                "id",
                &serde::test_support::CoreTestRecord::get_id,
                &serde::test_support::CoreTestRecord::set_id,
                serde::FieldOptions::init().with_db(serde::FieldOptionsDb::init().pk())>{},
        };
    }

    static constexpr std::string_view table_name()
    {
        return "core_test_records";
    }
};

TEST(StringLiteral, StringViewExcludesTheTrailingNul)
{
    constexpr serde::StringLiteral literal{"hello"};

    EXPECT_EQ(literal.string_view(), "hello");
    EXPECT_EQ(literal.string_view().size(), 5U);
}

TEST(StringLiteral, EqualLiteralsOfSameLengthCompareEqual)
{
    constexpr serde::StringLiteral first{"abc"};
    constexpr serde::StringLiteral second{"abc"};

    EXPECT_TRUE(first == second);
}

TEST(StringLiteral, SameLengthLiteralsWithDifferentContentCompareUnequal)
{
    constexpr serde::StringLiteral first{"abc"};
    constexpr serde::StringLiteral second{"abd"};

    EXPECT_FALSE(first == second);
}

TEST(StringLiteral, DifferentLengthLiteralsCompareUnequal)
{
    constexpr serde::StringLiteral first{"abc"};
    constexpr serde::StringLiteral second{"abcd"};

    EXPECT_FALSE(first == second);
}

TEST(FieldOptionsDb, InitDefaultsToNullableWithNoFlags)
{
    constexpr auto options = serde::FieldOptionsDb::init();

    EXPECT_FALSE(options.m_primary_key);
    EXPECT_FALSE(options.m_unique);
    EXPECT_TRUE(options.m_nullable);
    EXPECT_FALSE(options.m_skip_insert);
    EXPECT_FALSE(options.m_skip_update);
}

TEST(FieldOptionsDb, MutatorsChainWithoutMutatingTheOriginal)
{
    constexpr auto base = serde::FieldOptionsDb::init();
    constexpr auto derived = base.pk().not_null().no_insert().no_update();

    EXPECT_TRUE(derived.m_primary_key);
    EXPECT_FALSE(derived.m_nullable);
    EXPECT_TRUE(derived.m_skip_insert);
    EXPECT_TRUE(derived.m_skip_update);
    // Original stays untouched — every mutator on FieldOptionsDb returns a modified copy.
    EXPECT_FALSE(base.m_primary_key);
    EXPECT_TRUE(base.m_nullable);
}

TEST(FieldOptionsDb, ReferencesStoresReferencedTableAndColumn)
{
    constexpr auto derived = serde::FieldOptionsDb::init().references("users", "id");

    EXPECT_EQ(std::string_view{derived.m_ref_table}, "users");
    EXPECT_EQ(std::string_view{derived.m_ref_column}, "id");
}

TEST(FieldOptions, WithDbAttachesTheDbOptionsBlock)
{
    constexpr auto db_options = serde::FieldOptionsDb::init().pk();
    constexpr auto options = serde::FieldOptions::init().with_db(db_options);

    EXPECT_TRUE(options.m_db.m_primary_key);
}

TEST(FieldOptions, QueryMetadataDefaultsToNoneAndAnd)
{
    constexpr auto options = serde::FieldOptions::init();

    EXPECT_EQ(options.m_query_role, serde::QueryRole::none);
    EXPECT_EQ(options.m_query_join, serde::QueryJoin::And);
    EXPECT_FALSE(options.m_cache_key);
    EXPECT_FALSE(options.m_created_at);
    EXPECT_FALSE(options.m_updated_at);
    EXPECT_FALSE(options.m_version);
    EXPECT_FALSE(options.m_soft_delete);
    EXPECT_EQ(options.m_ttl_seconds, 0U);
}

TEST(FieldOptions, QueryCacheTimestampWrappersReturnCopies)
{
    constexpr auto base = serde::FieldOptions::init();
    constexpr auto filtered = base.query_filter_or()
                                  .cache_key()
                                  .ttl(30)
                                  .created_at()
                                  .updated_at()
                                  .version()
                                  .soft_delete();

    EXPECT_EQ(filtered.m_query_role, serde::QueryRole::filter);
    EXPECT_EQ(filtered.m_query_join, serde::QueryJoin::Or);
    EXPECT_TRUE(filtered.m_cache_key);
    EXPECT_EQ(filtered.m_ttl_seconds, 30U);
    EXPECT_TRUE(filtered.m_created_at);
    EXPECT_TRUE(filtered.m_updated_at);
    EXPECT_TRUE(filtered.m_version);
    EXPECT_TRUE(filtered.m_soft_delete);
    EXPECT_EQ(base.m_query_role, serde::QueryRole::none);
    EXPECT_EQ(base.m_query_join, serde::QueryJoin::And);
    EXPECT_FALSE(base.m_cache_key);
}

TEST(FieldOptions, EveryQueryRoleWrapperMapsToItsQueryRole)
{
    EXPECT_EQ(
        serde::FieldOptions::init().query_filter_and().m_query_role,
        serde::QueryRole::filter
    );
    EXPECT_EQ(serde::FieldOptions::init().query_limit().m_query_role, serde::QueryRole::limit);
    EXPECT_EQ(serde::FieldOptions::init().query_offset().m_query_role, serde::QueryRole::offset);
    EXPECT_EQ(
        serde::FieldOptions::init().query_order_by().m_query_role,
        serde::QueryRole::order
    );
    EXPECT_EQ(serde::FieldOptions::init().query_ignore().m_query_role, serde::QueryRole::ignore);
}

TEST(FieldOptions, WireOptionsDefaultToAllOpsAndNoPattern)
{
    constexpr auto options = serde::FieldOptions::init();

    EXPECT_EQ(options.m_wire_ops, 0xFF);
    EXPECT_TRUE(options.m_pattern.empty());
}

TEST(FieldOptions, WireOpWrappersComposeWithoutMutatingTheOriginal)
{
    using Descriptor = serde::DataFieldDesc<
        "count",
        &serde::test_support::GeneratedTestRecord::count,
        serde::FieldOptions::init().only({serde::WireOp::create, serde::WireOp::read})>;

    constexpr auto base = serde::FieldOptions::init();
    constexpr auto enabled = base.only({serde::WireOp::create, serde::WireOp::read});
    constexpr auto narrowed = enabled.not_on({serde::WireOp::create});

    EXPECT_TRUE(serde::WireOps::enabled<Descriptor>(serde::WireOp::create));
    EXPECT_TRUE(serde::WireOps::enabled<Descriptor>(serde::WireOp::read));
    EXPECT_FALSE(serde::WireOps::enabled<Descriptor>(serde::WireOp::update));
    EXPECT_EQ(narrowed.m_wire_ops, serde::WireOps::op_bit(serde::WireOp::read));
    EXPECT_EQ(base.m_wire_ops, 0xFF);
    EXPECT_EQ(serde::FieldOptions::init().none_on_wire().m_wire_ops, 0);
}

TEST(MetadataBuilder, GeneratedFieldsBecomeUsableDataMemberDescriptors)
{
    using Fields =
        decltype(serde::MetadataBuilder::generated_fields<serde::test_support::GeneratedTestRecord>());
    using First = std::tuple_element_t<0, Fields>;
    using Second = std::tuple_element_t<1, Fields>;

    static_assert(std::same_as<First::ValueType, std::string>);
    static_assert(std::same_as<Second::ValueType, std::int64_t>);

    serde::test_support::GeneratedTestRecord record{"ok", 7};
    EXPECT_EQ(serde::FieldAccess::value<First>(record), "ok");

    serde::FieldAccess::set<First>(record, std::string{"changed"});
    EXPECT_EQ(record.code, "changed");
}

TEST(ValueKindRules, ClassifiesEveryKnownCppType)
{
    EXPECT_EQ(serde::ValueKindRules::of<std::string>(), serde::ValueKind::STRING);
    EXPECT_EQ(serde::ValueKindRules::of<bool>(), serde::ValueKind::BOOLEAN);
    EXPECT_EQ(serde::ValueKindRules::of<std::int64_t>(), serde::ValueKind::INT64);
    EXPECT_EQ(serde::ValueKindRules::of<std::uint64_t>(), serde::ValueKind::UINT64);
    EXPECT_EQ(serde::ValueKindRules::of<std::int32_t>(), serde::ValueKind::INT32);
    EXPECT_EQ(serde::ValueKindRules::of<std::uint32_t>(), serde::ValueKind::UINT32);
    EXPECT_EQ(serde::ValueKindRules::of<double>(), serde::ValueKind::DOUBLE);
    EXPECT_EQ(serde::ValueKindRules::of<float>(), serde::ValueKind::FLOAT);
    EXPECT_EQ(serde::ValueKindRules::of<uuids::uuid>(), serde::ValueKind::UUID);
    EXPECT_EQ(
        serde::ValueKindRules::of<std::chrono::system_clock::time_point>(),
        serde::ValueKind::TIMESTAMP
    );
}

TEST(ValueKindRules, UnrecognizedTypeFallsBackToOther)
{
    EXPECT_EQ(serde::ValueKindRules::of<std::vector<int>>(), serde::ValueKind::OTHER);
}

TEST(ModelInfo, FindsFieldFlaggedPrimaryKey)
{
    EXPECT_EQ(
        serde::ModelInfo::pk_column_name<serde::test_support::CoreTestRecord>(),
        "id"
    );
}
