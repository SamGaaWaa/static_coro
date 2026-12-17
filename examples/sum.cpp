#include <static_coro.hpp>

#include <cstdint>
#include <iostream>
#include <optional>
#include <type_traits>
#include <utility>

// A sender that sums 1..10 using a stack-allocated (static) coroutine.
struct sum_sender
{
    using sender_concept = stdexec::sender_tag;
    using completion_signatures =
        stdexec::completion_signatures<stdexec::set_value_t(std::uint64_t)>;

    template <class R>
    struct coro_op : static_coro::operation_state_base<coro_op<R>>
    {
        std::optional<R> r; // Optional so that the probe can default-construct.
        int i = 0;
        std::uint64_t sum = 0;

        STATIC_CORO_BEGIN
            for (; i < 10; ++i)
            {
                STATIC_CORO_AWAIT(stdexec::just(i + 1) |
                                  stdexec::then([this](int x) noexcept { sum += x; }));
            }
            STATIC_CORO_RETURN_VALUE(sum)
        STATIC_CORO_END

        consteval coro_op() = default;

        template <class _R>
        coro_op(_R &&rr) : r(std::in_place, std::forward<_R>(rr))
        {
        }

        auto &get_receiver() noexcept { return *r; }
    };

    template <class R>
    stdexec::operation_state auto connect(R &&r) &&
    {
        return static_coro::make_op<coro_op<std::decay_t<R>>>(std::forward<R>(r));
    }
};

static_assert(stdexec::sender<sum_sender>);

int main()
{
    auto [sum] = stdexec::sync_wait(sum_sender{}).value();
    std::cout << sum << '\n';
}
