#pragma once

#include <flow/dsl/walk.hpp>
#include <flow/func_list.hpp>
#include <flow/graph_common.hpp>

#include <stdx/ct_string.hpp>
#include <stdx/cx_multimap.hpp>
#include <stdx/cx_set.hpp>
#include <stdx/cx_vector.hpp>
#include <stdx/span.hpp>
#include <stdx/static_assert.hpp>
#include <stdx/tuple_algorithms.hpp>
#include <stdx/type_traits.hpp>
#include <stdx/utility.hpp>

#include <boost/mp11/set.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <utility>

namespace flow {
namespace detail {
template <typename T> using is_duplicated = std::bool_constant<(T::size() > 1)>;

template <typename CTNode, typename Nexus, typename Output>
concept is_output_compatible = requires(CTNode n) {
    {
        Output::template create_node<Nexus>(n)
    } -> std::same_as<typename Output::node_t>;
};

template <typename T, auto Sep = stdx::cts_t<stdx::ct_string{", "}>{}>
constexpr static auto error_join =
    T{}.join(stdx::cts_t<"">{}, [](auto x, auto y) {
        using namespace stdx::literals;
        return x + Sep + y;
    });

template <std::size_t Sz> consteval auto to_ct_str(std::string_view s) {
    return stdx::ct_string<Sz + 1>{s.data(), s.size()};
}

constexpr inline auto index(auto const &map, std::size_t idx) {
    return std::next(std::begin(map), idx);
}

template <std::size_t I> consteval auto src_node_name(auto const &map) {
    return index(map, I)->key.second;
}

template <std::size_t I, std::size_t J>
consteval auto dest_node_name(auto const &map) {
    return index(index(map, I)->value, J)->second;
}

constexpr inline auto make_edge = [](auto p) {
    using namespace stdx::literals;
    return p.first + " -> "_ctst + p.second;
};

template <auto Name, typename LogPolicy,
          template <stdx::ct_string, typename, std::size_t> typename Impl>
struct graph_builder : stdx::with_shrunk_name<Name> {
    // NOLINTBEGIN(readability-function-cognitive-complexity)
    template <typename Output, typename Nexus, std::size_t N, std::size_t E>
    [[nodiscard]] constexpr static auto make_graph(auto const &nodes,
                                                   auto const &edges) {
        using output_node_t = typename Output::node_t;
        using graph_t = stdx::cx_multimap<output_node_t, output_node_t, N, E>;
        graph_t g{};
        for_each([&]<typename Node>(
                     Node n) { g.put(Output::template create_node<Nexus>(n)); },
                 nodes);

        auto const named_nodes = stdx::apply_indices<detail::node_id_t>(nodes);
        for_each(
            [&]<typename Lhs, typename Rhs, typename Cond>(
                dsl::edge<Lhs, Rhs, Cond> const &) {
                auto const lhs = get<detail::node_id_t<Lhs>>(named_nodes);
                auto const rhs = get<detail::node_id_t<Rhs>>(named_nodes);

                using lhs_t = std::remove_cvref_t<decltype(lhs)>;
                using rhs_t = std::remove_cvref_t<decltype(rhs)>;
                using lhs_cond_t = std::remove_cvref_t<decltype(lhs.condition)>;
                using rhs_cond_t = std::remove_cvref_t<decltype(rhs.condition)>;

                using edge_ps_t = decltype(Cond::predicates);
                constexpr auto node_ps = stdx::to_unsorted_set(stdx::tuple_cat(
                    lhs_t::condition.predicates, rhs_t::condition.predicates));

                stdx::for_each(
                    [&]<typename P>(P const &) {
                        STATIC_ASSERT(
                            (stdx::contains_type<edge_ps_t, P>),
                            "The conditions on the sequence ({} >> {})[{}] are "
                            "weaker than those on {}[{}] or {}[{}]. "
                            "Specifically, the sequence is missing the "
                            "predicate: {}",
                            stdx::constant_name_of_v<lhs_t>,
                            stdx::constant_name_of_v<rhs_t>,
                            stdx::constant_name_of_v<Cond>,
                            stdx::constant_name_of_v<lhs_t>,
                            stdx::constant_name_of_v<lhs_cond_t>,
                            stdx::constant_name_of_v<rhs_t>,
                            stdx::constant_name_of_v<rhs_cond_t>, P);
                    },
                    node_ps);

                g.put(Output::template create_node<Nexus>(lhs),
                      Output::template create_node<Nexus>(rhs));
            },
            edges);
        return g;
    }
    // NOLINTEND(readability-function-cognitive-complexity)

    template <typename Node, typename Graph>
    [[nodiscard]] constexpr static auto is_source_of(Node const &node,
                                                     Graph const &g) -> bool {
        return std::find_if(g.begin(), g.end(), [&](auto const &entry) {
                   return entry.value.contains(node);
               }) == g.end();
    }

    template <typename Graph>
    [[nodiscard]] constexpr static auto get_sources(Graph const &g)
        -> stdx::cx_set<typename Graph::key_type, Graph::capacity()> {
        stdx::cx_set<typename Graph::key_type, Graph::capacity()> s;
        for (auto const &entry : g) {
            s.insert(entry.key);
        }
        for (auto const &entry : g) {
            for (auto const &dst : entry.value) {
                s.erase(dst);
            }
        }
        return s;
    }

    template <typename Output, typename Graph>
    [[nodiscard]] constexpr static auto topo_sort(Graph &g)
        -> std::pair<Output, Graph> {
        stdx::cx_vector<typename Graph::key_type, Graph::capacity()>
            ordered_list{};

        auto sources = get_sources(g);
        while (not sources.empty()) {
            auto n = sources.pop_back();
            ordered_list.push_back(n);

            if (g.contains(n)) {
                auto ms = g.get(n);
                if (ms.empty()) {
                    g.erase(n);
                } else {
                    for (auto const &entry : ms) {
                        g.erase(n, entry);
                        if (is_source_of(entry, g)) {
                            sources.insert(entry);
                        }
                    }
                }
            }
        }

        using span_t =
            stdx::span<typename Graph::key_type const, Graph::capacity()>;
        return {Output{span_t{ordered_list}}, g};
    }

    [[noreturn]] constexpr static auto diagnose_cycle(auto edges) {
        using leftover_edges_t = decltype(stdx::transform(make_edge, edges));
        using namespace stdx::literals;
        STATIC_ASSERT(false,
                      "Topological sort failed: cycle in flow.\n\nUnresolved "
                      "edges involved in cycle:\n{}\n\n",
                      (error_join<leftover_edges_t, "\n"_ctst>));
    }

    // Use mp11 sets to compare identity types for membership and duplicate
    // checks. Names are only formed for the error messages.
    template <typename IdSet> struct not_in_q {
        template <typename N>
        using fn = boost::mp11::mp_not<
            boost::mp11::mp_set_contains<IdSet, detail::node_id_t<N>>>;
    };
    template <typename Ids> struct duplicated_q {
        template <typename N>
        using fn = std::bool_constant<(
            boost::mp11::mp_count<Ids, detail::node_id_t<N>>::value > 1)>;
    };
    struct same_id_q {
        template <typename A, typename B>
        using fn = std::is_same<detail::node_id_t<A>, detail::node_id_t<B>>;
    };
    template <typename L>
    using names_of_t = boost::mp11::mp_apply<
        stdx::tuple, boost::mp11::mp_transform<stdx::constant_name_of_t, L>>;

    // NOLINTNEXTLINE (readability-function-cognitive-complexity)
    constexpr static void check_for_missing_nodes(auto nodes,
                                                  auto mentioned_nodes) {
        using node_list_t =
            boost::mp11::mp_rename<decltype(nodes), boost::mp11::mp_list>;
        using mentioned_list_t = boost::mp11::mp_unique<boost::mp11::mp_rename<
            decltype(mentioned_nodes), boost::mp11::mp_list>>;
        using node_ids_t =
            boost::mp11::mp_transform<detail::node_id_t, node_list_t>;
        using node_id_set_t = boost::mp11::mp_unique<node_ids_t>;

        using missing_nodes_t =
            boost::mp11::mp_copy_if_q<mentioned_list_t,
                                      not_in_q<node_id_set_t>>;
        STATIC_ASSERT(
            (boost::mp11::mp_empty<missing_nodes_t>::value),
            "One or more steps are referenced in the flow ({}) but not "
            "explicitly added with the * operator. The missing steps are: "
            "{}.",
            Name, error_join<names_of_t<missing_nodes_t>>);

        using duplicate_nodes_t = boost::mp11::mp_unique_if_q<
            boost::mp11::mp_copy_if_q<node_list_t, duplicated_q<node_ids_t>>,
            same_id_q>;
        STATIC_ASSERT(
            (boost::mp11::mp_empty<duplicate_nodes_t>::value),
            "One or more steps in the flow ({}) are explicitly added more than "
            "once using the * operator. The duplicate steps are: {}.",
            Name, error_join<names_of_t<duplicate_nodes_t>>);
    }

    template <typename Nexus = void, typename Graph>
    [[nodiscard]] constexpr static auto build(Graph const &input) {
        auto nodes = flow::dsl::get_nodes(input);
        auto mentioned_nodes = flow::dsl::get_all_mentioned_nodes(input);

        check_for_missing_nodes(nodes, mentioned_nodes);

        auto node_set = stdx::to_unsorted_set(nodes);
        auto edges = stdx::to_unsorted_set(flow::dsl::get_edges(input));

        constexpr auto node_capacity = stdx::tuple_size_v<decltype(node_set)>;
        constexpr auto edge_capacity = edge_size(node_set, edges);

        using output_t = Impl<stdx::name_of_v<Graph>, LogPolicy, node_capacity>;
        static_assert(
            all_of(
                []<typename N>(N const &) {
                    return is_output_compatible<N, Nexus, output_t>;
                },
                node_set),
            "Output node type is not compatible with given input nodes");

        auto g = make_graph<output_t, Nexus, node_capacity, edge_capacity>(
            node_set, edges);
        return topo_sort<output_t>(g);
    }

    using interface_t = auto (*)() -> void;

    template <typename Initialized, typename Nexus> class built_flow {
        constexpr static auto built() {
            constexpr auto v = Initialized::value;
            constexpr auto built = build<Nexus>(v);

            if constexpr (not built.second.empty()) {
                constexpr auto leftover_edges =
                    [&]<std::size_t... Is>(std::index_sequence<Is...>) {
                        auto const edges_for =
                            [&]<std::size_t I, std::size_t... Js>(
                                std::index_sequence<Js...>) {
                                return stdx::tuple{std::pair{
                                    stdx::cts_t<to_ct_str<std::size(
                                        src_node_name<I>(built.second))>(
                                        src_node_name<I>(built.second))>{},
                                    stdx::cts_t<to_ct_str<std::size(
                                        dest_node_name<I, Js>(built.second))>(
                                        dest_node_name<I, Js>(
                                            built.second))>{}}...};
                            };

                        return stdx::tuple_cat(
                            edges_for.template operator()<Is>(
                                std::make_index_sequence<std::size(
                                    index(built.second, Is)->value)>{})...);
                    }(std::make_index_sequence<std::size(built.second)>{});
                diagnose_cycle(leftover_edges);
            }

            using impl_t = typename decltype(built)::first_type;
            constexpr auto nodes = built.first.nodes;
            return [&]<std::size_t... Is>(std::index_sequence<Is...>) {
                return
                    typename impl_t::template finalized_t<nodes[Is].first...>{};
            }(std::make_index_sequence<std::size(nodes)>{});
        }

        constexpr static auto run() { built()(); }

      public:
        // NOLINTNEXTLINE(google-explicit-constructor)
        constexpr explicit(false) operator interface_t() const { return run; }
        constexpr auto operator()() const { return run(); }
        constexpr static bool active = decltype(built())::active;
    };

    template <typename Initialized, typename Nexus = void>
    [[nodiscard]] constexpr static auto render()
        -> built_flow<Initialized, Nexus> {
        return {};
    }
};
} // namespace detail

template <stdx::ct_string Name, typename LogPolicy = log_policy_t<Name>,
          template <stdx::ct_string, typename, std::size_t> typename Impl =
              func_list>
using graph_builder =
    detail::graph_builder<stdx::shrink<Name>(), LogPolicy, Impl>;
} // namespace flow
