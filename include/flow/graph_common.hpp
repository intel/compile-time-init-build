#pragma once

#include <stdx/ct_string.hpp>

#include <boost/mp11/algorithm.hpp>
#include <boost/mp11/list.hpp>

#include <algorithm>
#include <cstddef>
#include <type_traits>

namespace flow {
namespace detail {
template <typename N> using node_id_t = typename N::id_t;

template <typename E> using edge_src_id_t = node_id_t<typename E::source_t>;
template <typename E> using edge_dst_id_t = node_id_t<typename E::dest_t>;
} // namespace detail

// The largest number of edges touching any one node. Counting identity types
// with mp_count avoids instantiating anything per (node, edge) pair.
[[nodiscard]] constexpr auto edge_size(auto const &nodes, auto const &edges)
    -> std::size_t {
    namespace mp = boost::mp11;
    using edge_list =
        mp::mp_rename<std::remove_cvref_t<decltype(edges)>, mp::mp_list>;
    using endpoints =
        mp::mp_append<mp::mp_transform<detail::edge_src_id_t, edge_list>,
                      mp::mp_transform<detail::edge_dst_id_t, edge_list>>;
    using node_list =
        mp::mp_rename<std::remove_cvref_t<decltype(nodes)>, mp::mp_list>;
    return []<typename... Ns>(mp::mp_list<Ns...>) {
        return std::max({std::size_t{1},
                         std::size_t{mp::mp_count<
                             endpoints, detail::node_id_t<Ns>>::value}...});
    }(node_list{});
}

namespace detail {
template <typename N> struct matching_source {
    template <typename Edge>
    using fn = std::bool_constant<stdx::name_of_v<N> ==
                                  stdx::name_of_v<typename Edge::source_t>>;
};

template <typename N> struct matching_dest {
    template <typename Edge>
    using fn = std::bool_constant<stdx::name_of_v<N> ==
                                  stdx::name_of_v<typename Edge::dest_t>>;
};

template <typename T> struct matching_name {
    template <typename U>
    using fn = std::bool_constant<stdx::name_of_v<T> == stdx::name_of_v<U>>;
};

template <typename Nodes> struct contained_edge_q {
    template <typename Edge>
    using fn = std::bool_constant<
        not boost::mp11::mp_empty<boost::mp11::mp_copy_if_q<
            Nodes, matching_name<typename Edge::source_t>>>::value and
        not boost::mp11::mp_empty<boost::mp11::mp_copy_if_q<
            Nodes, matching_name<typename Edge::dest_t>>>::value>;
};

template <template <typename> typename Matcher, typename Edges>
struct has_no_edge_q {
    template <typename Node>
    using fn =
        boost::mp11::mp_empty<boost::mp11::mp_copy_if_q<Edges, Matcher<Node>>>;
};

template <typename E> using parent_of = typename E::source_t;
template <typename E> using child_of = typename E::dest_t;

template <typename Node, typename Edges>
using parents_of = boost::mp11::mp_transform<
    parent_of, boost::mp11::mp_copy_if_q<Edges, matching_dest<Node>>>;

template <typename Node, typename Edges>
using children_of = boost::mp11::mp_transform<
    child_of, boost::mp11::mp_copy_if_q<Edges, matching_source<Node>>>;

template <typename...> struct descendant_of_q;

template <typename L, typename Start, typename Edges>
using any_descendants =
    boost::mp11::mp_any_of_q<L, descendant_of_q<Start, Edges>>;

template <typename Start, typename Edges> struct descendant_of_q<Start, Edges> {
    template <typename Node>
    using fn = boost::mp11::mp_eval_if_c<
        stdx::name_of_v<Node> == stdx::name_of_v<Start>, std::true_type,
        any_descendants, parents_of<Node, Edges>, Start, Edges>;
};

template <typename...> struct ancestor_of_q;

template <typename L, typename Start, typename Edges>
using any_ancestors = boost::mp11::mp_any_of_q<L, ancestor_of_q<Start, Edges>>;

template <typename Start, typename Edges> struct ancestor_of_q<Start, Edges> {
    template <typename Node>
    using fn = boost::mp11::mp_eval_if_c<
        stdx::name_of_v<Node> == stdx::name_of_v<Start>, std::true_type,
        any_ancestors, children_of<Node, Edges>, Start, Edges>;
};
} // namespace detail
} // namespace flow
