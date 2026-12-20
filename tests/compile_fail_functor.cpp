#include <static_coro.hpp>

struct non_noexcept_work
{
    static constexpr void resume(auto &ctx)
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_RETURN_VALUE(1)
        STATIC_CORO_END
    }
};

struct value_only_receiver
{
    using receiver_concept = stdexec::receiver_tag;

    void set_value(int) noexcept {}
    auto get_env() const noexcept { return stdexec::env<>{}; }
};

using sigs = static_coro::completion_signatures<
    stdexec::set_value_t(int)>;

int main()
{
    auto sndr = static_coro::make_sender<non_noexcept_work, sigs>();
    auto op = stdexec::connect(std::move(sndr), value_only_receiver{});
    stdexec::start(op);
}
