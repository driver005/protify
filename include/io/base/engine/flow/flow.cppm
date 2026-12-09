export module io_base_engine:flow;

import std;
import shared;
import io_base_leverage;
import io_buffering;

export import :flow_sender;
export import :flow_receiver;
export import :flow_socket;

export namespace io::base::flow {

template<::shared::HandlerController Controller, typename... Ts>
class Flow
{
public:
    /**
     * @brief Binds a flow to its leverager and controller; recipes start empty.
     * @param lev leverager handed to every recipe.
     * @param ctrl controller handed to every recipe.
     */
    Flow(leverage::Leverager<leverage::Context>& lev, Controller ctrl) :
        m_leverager(lev),
        m_controller(ctrl)
    {
    }

    /**
     * @brief Appends a lazily built `T` recipe and returns a new flow.
     * @tparam T component type to add.
     * @tparam Args arguments forwarded to `T`'s constructor.
     * @param shared read callback shared with the new component.
     * @param args extra constructor arguments.
     * @return a new `Flow` whose type pack includes `T`.
     */
    template<typename T, typename... Args>
        requires ::shared::FlowBase<T, Controller, leverage::Leverager<leverage::Context>>
    auto add(::shared::ReadCallback shared, Args... args)
    {
        // Stash a lazy recipe — nothing gets built yet, just captures what's needed to build
        // `T` once the leverager/controller are actually available.
        auto recipe = [=](auto& lev, auto& ctrl)
        {
            return T{shared, lev, ctrl, args...};
        };
        // Hand back a new Flow whose recipe tuple grows by one — the old *this stays untouched.
        return Flow<Controller, Ts..., decltype(recipe)>{
            m_leverager,
            m_controller,
            std::tuple_cat(m_recipes, std::make_tuple(recipe))
        };
    }

    // Build: Triggers instantiation
    /**
     * @brief Instantiates every queued recipe, in order.
     * @return a tuple of components, in insertion order.
     */
    auto build()
    {
        return std::apply(
            [&](auto&... recipes)
            {
                return std::make_tuple(recipes(m_leverager, m_controller)...);
            },
            m_recipes
        );
    }

private:
    // Private constructor for internal builder transitions
    /**
     * @brief Internal builder ctor carrying the old recipes plus the new one.
     * @param lev leverager to carry forward.
     * @param ctrl controller to carry forward.
     * @param recipes concatenated recipe tuple.
     */
    Flow(leverage::Leverager<leverage::Context>& lev, Controller ctrl, auto recipes) :
        m_leverager(lev),
        m_controller(ctrl),
        m_recipes(recipes)
    {
    }

    leverage::Leverager<leverage::Context>&
        m_leverager; // FIXME(clang-tidy): cppcoreguidelines-avoid-const-or-ref-data-members —
                     // switching to a pointer would change nullability/rebinding semantics
                     // across the builder chain (add()/build()); not a mechanical fix
    Controller m_controller;
    std::tuple<Ts...> m_recipes = std::make_tuple();
};

} // namespace io::base::flow
