module;

export module serde_core:metadata_builder;

import std;
import :metadata_field_options;
import :metadata_wire;

export namespace serde {

/** @brief Converts `T::field_metadata()` into the descriptor tuple serde consumes. */
struct MetadataBuilder
{
    template<typename T>
    static constexpr auto generated_fields();
    template<typename T, WireView Mask>
    static consteval auto wire_fields();
};

template<typename T>
constexpr auto MetadataBuilder::generated_fields()
{
    using Metadata = decltype(T::field_metadata());
    return []<std::size_t... I>(std::index_sequence<I...>)
    {
        return std::tuple<typename std::tuple_element_t<I, Metadata>::Descriptor...>{};
    }(std::make_index_sequence<std::tuple_size_v<Metadata>>{});
}

/** @brief Builds the wire key list for one view from `T::field_metadata()`. */
template<typename T, WireView Mask>
consteval auto MetadataBuilder::wire_fields()
{
    using Metadata = decltype(T::field_metadata());
    constexpr std::size_t total = std::tuple_size_v<Metadata>;

    class Entry
    {
    public:
        std::string_view name;
        std::uint16_t order;
        std::uint16_t declaration;
    };

    constexpr std::size_t count = []<std::size_t... I>(std::index_sequence<I...>)
    {
        return (
            std::size_t{0} + ... +
            (std::tuple_element_t<I, Metadata>::options.matched(Mask) ? 1u : 0u)
        );
    }(std::make_index_sequence<total>{});

    std::array<Entry, count> entries{};
    std::size_t written = 0;
    [&]<std::size_t... I>(std::index_sequence<I...>)
    {
        (
            [&]
            {
                using Meta = std::tuple_element_t<I, Metadata>;
                if (const auto* use = Meta::options.matched(Mask)) {
                    entries[written++] = Entry{
                        use->name.empty() ? Meta::name.string_view()
                                          : static_cast<std::string_view>(use->name),
                        use->order,
                        static_cast<std::uint16_t>(I)
                    };
                }
            }(),
            ...);
    }(std::make_index_sequence<total>{});

    for (std::size_t i = 1; i < count; ++i) {
        Entry key = entries[i];
        std::size_t j = i;
        while (j > 0 && (key.order < entries[j - 1].order ||
                         (key.order == entries[j - 1].order &&
                          key.declaration < entries[j - 1].declaration))) {
            entries[j] = entries[j - 1];
            --j;
        }
        entries[j] = key;
    }

    std::array<std::string_view, count> result{};
    for (std::size_t i = 0; i < count; ++i) {
        result[i] = entries[i].name;
    }
    return result;
}

} // namespace serde
