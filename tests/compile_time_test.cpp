#include "test_support.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <exception>
#include <type_traits>
#include <utility>

namespace
{

using static_coro_test::recording_receiver;
using static_coro_test::sum_coro;

// A coroutine that awaits several different sender types. Connecting this
// sender forces the compiler to instantiate every await in the coroutine.
struct many_awaits_coro
{
    using sender_concept = stdexec::sender_tag;
    using completion_signatures = stdexec::completion_signatures<
        stdexec::set_value_t(std::uint64_t),
        stdexec::set_error_t(std::exception_ptr),
        stdexec::set_stopped_t()>;

    template <class R>
    struct coro_op : static_coro::operation_state_base<coro_op<R>>
    {
        std::optional<R> r;
        std::uint64_t sum = 0;

        STATIC_CORO_BEGIN
            STATIC_CORO_AWAIT(stdexec::just());
            STATIC_CORO_AWAIT(stdexec::just(1) | stdexec::then([this](int v) noexcept {
                sum += static_cast<std::uint64_t>(v);
            }));
            STATIC_CORO_AWAIT(stdexec::just(2) | stdexec::let_value([](int v) {
                return stdexec::just(v + 1);
            }) | stdexec::then([this](int v) noexcept {
                sum += static_cast<std::uint64_t>(v);
            }));
            STATIC_CORO_AWAIT(stdexec::when_all(stdexec::just(3), stdexec::just(4)) |
                              stdexec::then([this](int a, int b) noexcept {
                                  sum += static_cast<std::uint64_t>(a + b);
                              }));
            STATIC_CORO_AWAIT(stdexec::starts_on(stdexec::inline_scheduler{},
                                                 stdexec::just(5)) |
                              stdexec::then([this](int v) noexcept {
                                  sum += static_cast<std::uint64_t>(v);
                              }));
            STATIC_CORO_AWAIT(stdexec::schedule(stdexec::inline_scheduler{}));
            STATIC_CORO_AWAIT(stdexec::read_env(stdexec::get_stop_token) |
                              stdexec::then([](std::stop_token) noexcept {}));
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
    stdexec::operation_state auto connect(R &&rr) &&
    {
        return static_coro::make_op<coro_op<std::decay_t<R>>>(std::forward<R>(rr));
    }
};

// Compile-only coverage for the error and stopped completion channels.
struct error_stopped_coro
{
    using sender_concept = stdexec::sender_tag;
    using completion_signatures = stdexec::completion_signatures<
        stdexec::set_value_t(std::uint64_t),
        stdexec::set_error_t(std::exception_ptr),
        stdexec::set_stopped_t()>;

    template <class R>
    struct coro_op : static_coro::operation_state_base<coro_op<R>>
    {
        std::optional<R> r;

        STATIC_CORO_BEGIN
            STATIC_CORO_AWAIT(stdexec::just_error(
                std::make_exception_ptr(std::runtime_error("compile-only"))));
            STATIC_CORO_AWAIT(stdexec::just_stopped());
            STATIC_CORO_RETURN_VALUE(0)
        STATIC_CORO_END

        consteval coro_op() = default;

        template <class _R>
        coro_op(_R &&rr) : r(std::in_place, std::forward<_R>(rr))
        {
        }

        auto &get_receiver() noexcept { return *r; }
    };

    template <class R>
    stdexec::operation_state auto connect(R &&rr) &&
    {
        return static_coro::make_op<coro_op<std::decay_t<R>>>(std::forward<R>(rr));
    }
};

struct plus_one
{
    std::uint64_t operator()(std::uint64_t v) const noexcept { return v + 1; }
};

struct to_just
{
    auto operator()(std::uint64_t v) const noexcept { return stdexec::just(v); }
};

// Connecting instantiates make_op, the frame-size probe, and all awaits.
static_assert(stdexec::sender<many_awaits_coro>);
using many_op_t = decltype(stdexec::connect(std::declval<many_awaits_coro>(),
                                            std::declval<recording_receiver>()));
static_assert(stdexec::operation_state<many_op_t>);

static_assert(stdexec::sender<error_stopped_coro>);
using error_stopped_op_t = decltype(stdexec::connect(std::declval<error_stopped_coro>(),
                                                     std::declval<recording_receiver>()));
static_assert(stdexec::operation_state<error_stopped_op_t>);

// The coroutine sender itself can be composed with common sender algorithms.
using then_sender = decltype(std::declval<sum_coro>() | stdexec::then(plus_one{}));
static_assert(stdexec::sender<then_sender>);

using let_sender = decltype(stdexec::let_value(std::declval<sum_coro>(), to_just{}));
static_assert(stdexec::sender<let_sender>);

using when_all_sender =
    decltype(stdexec::when_all(std::declval<sum_coro>(), std::declval<sum_coro>()));
static_assert(stdexec::sender<when_all_sender>);

using continues_on_sender =
    decltype(stdexec::continues_on(std::declval<sum_coro>(), stdexec::inline_scheduler{}));
static_assert(stdexec::sender<continues_on_sender>);

using starts_on_sender =
    decltype(stdexec::starts_on(stdexec::inline_scheduler{}, std::declval<sum_coro>()));
static_assert(stdexec::sender<starts_on_sender>);

TEST(CompileTime, ManySenderKinds)
{
    using static_coro_test::loop_coro;

    // Also instantiate the operation states at runtime (without starting them).
    auto many = stdexec::connect(many_awaits_coro{}, recording_receiver{});
    auto error_stopped = stdexec::connect(error_stopped_coro{}, recording_receiver{});
    auto loop = stdexec::connect(loop_coro{0}, recording_receiver{});
    (void)many;
    (void)error_stopped;
    (void)loop;

    SUCCEED();
}

TEST(CompileTime, ManySenderKindsRun)
{
    static_coro_test::record out;
    auto op = stdexec::connect(many_awaits_coro{}, recording_receiver{&out, {}});
    stdexec::start(op);

    ASSERT_EQ(out.k, static_coro_test::record::kind::value);
    EXPECT_EQ(out.value, 1u + 3u + 7u + 5u);
}

TEST(Composition, Then)
{
    auto [value] = stdexec::sync_wait(sum_coro{} | stdexec::then(plus_one{})).value();
    EXPECT_EQ(value, 56u);
}

TEST(Composition, LetValue)
{
    auto [value] = stdexec::sync_wait(stdexec::let_value(sum_coro{}, to_just{})).value();
    EXPECT_EQ(value, 55u);
}

TEST(Composition, WhenAll)
{
    auto [a, b] = stdexec::sync_wait(stdexec::when_all(sum_coro{}, sum_coro{})).value();
    EXPECT_EQ(a, 55u);
    EXPECT_EQ(b, 55u);
}

TEST(Composition, ContinuesOnInlineScheduler)
{
    auto [value] =
        stdexec::sync_wait(stdexec::continues_on(sum_coro{}, stdexec::inline_scheduler{})).value();
    EXPECT_EQ(value, 55u);
}

TEST(Composition, StartsOnInlineScheduler)
{
    auto [value] =
        stdexec::sync_wait(stdexec::starts_on(stdexec::inline_scheduler{}, sum_coro{})).value();
    EXPECT_EQ(value, 55u);
}

} // namespace
