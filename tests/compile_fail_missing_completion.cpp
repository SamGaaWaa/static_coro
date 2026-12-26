#include <static_coro.hpp>

struct missing_completion_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_AWAIT(stdexec::just());
        STATIC_CORO_END
    }
};

using sigs = static_coro::completion_signatures<stdexec::set_value_t()>;

int main()
{
    (void)stdexec::sync_wait(
        static_coro::make_sender<missing_completion_work, sigs>());
}
