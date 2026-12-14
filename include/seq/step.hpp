#pragma once

#include <flow/dsl/subgraph_identity.hpp>
#include <log/log.hpp>
#include <nexus/detail/runtime_conditional.hpp>

#include <stdx/ct_string.hpp>

#include <cstdint>

namespace seq {
enum struct status : std::uint8_t { NOT_DONE, DONE };

using func_ptr = auto (*)() -> status;
using log_func_ptr = auto (*)() -> void;

namespace detail {
struct rt_step {
    using is_subgraph = void;

    func_ptr forward_ptr{};
    func_ptr backward_ptr{};
    log_func_ptr log_name{};

  private:
    [[nodiscard]] friend constexpr auto operator==(rt_step const &,
                                                   rt_step const &)
        -> bool = default;
};

template <auto Name, bool IsReference = true>
struct ct_step : rt_step, stdx::with_shrunk_name<Name> {
    using is_subgraph = void;
    using id_t = decltype(Name);

    constexpr static auto identity = flow::dsl::subgraph_identity::VALUE;
    constexpr static auto condition = cib::detail::always_condition;

    constexpr auto operator*() const -> ct_step<Name, false> {
        return {forward_ptr, backward_ptr, log_name};
    }
};
} // namespace detail

template <stdx::ct_string Name, bool IsReference = true>
using ct_step = detail::ct_step<stdx::shrink<Name>(), IsReference>;

/**
 * @param forward
 *      The function pointer to execute on a forward step.
 * @param backward
 *      The function pointer to execute on a backward step.
 *
 * @return
 *      Step that will execute the given function pointers.
 */
template <stdx::ct_string Name>
[[nodiscard]] constexpr auto step(func_ptr forward, func_ptr backward) {
    return ct_step<Name>{{forward, backward, [] {
                              CIB_TRACE("seq.step({})", stdx::cts_t<Name>{});
                          }}};
}
} // namespace seq
