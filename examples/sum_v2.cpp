#include <static_coro_v2.hpp>

#include <cstdint>
#include <iostream>

using sum_signatures = static_coro_v2::completion_signatures<
    stdexec::set_value_t(std::uint64_t)>;

struct sum_work
{
    int i = 0;
    std::uint64_t sum = 0;

    static constexpr void resume(auto &ctx) noexcept
    {
        STATIC_CORO_V2_BEGIN(ctx)
        for (; ctx.i < 10; ++ctx.i)
        {
            STATIC_CORO_V2_AWAIT(stdexec::just(ctx.i) |
                                 stdexec::then([&ctx](int v) noexcept {
                                     ctx.sum += static_cast<std::uint64_t>(v);
                                 }));
        }
        STATIC_CORO_V2_RETURN_VALUE(ctx.sum)
        STATIC_CORO_V2_END
    }
};

int main()
{
    auto [sum] = stdexec::sync_wait(
                     static_coro_v2::make_sender<sum_work, sum_signatures>())
                     .value();
    std::cout << sum << '\n'; // 45
}
