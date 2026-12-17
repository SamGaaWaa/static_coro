#include "test_support.hpp"

#include <static_coro_v2.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <exception>
#include <memory>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <utility>

namespace
{

using namespace static_coro_test;

using value_signatures = static_coro_v2::completion_signatures<
    stdexec::set_value_t(std::uint64_t)
#if !STATIC_CORO_USE_INPLACE_STORAGE
    ,
    stdexec::set_error_t(std::exception_ptr)
#endif
    >;

using int_signatures = static_coro_v2::completion_signatures<
    stdexec::set_value_t(int)>;

using fail_signatures = static_coro_v2::completion_signatures<
    stdexec::set_value_t(int),
    stdexec::set_error_t(std::exception_ptr)>;

using int_error_signatures = static_coro_v2::completion_signatures<
    stdexec::set_value_t(int),
    stdexec::set_error_t(int)>;

using error_code_signatures = static_coro_v2::completion_signatures<
    stdexec::set_value_t(int),
    stdexec::set_error_t(std::error_code)>;

struct custom_error
{
    int code;
};

using custom_error_signatures = static_coro_v2::completion_signatures<
    stdexec::set_value_t(int),
    stdexec::set_error_t(custom_error)>;

using stop_signatures = static_coro_v2::completion_signatures<
    stdexec::set_value_t(int),
    stdexec::set_stopped_t()>;

using async_signatures = static_coro_v2::completion_signatures<
    stdexec::set_value_t(std::uint64_t),
    stdexec::set_error_t(std::exception_ptr),
    stdexec::set_stopped_t()>;

struct sum_work
{
    int i = 0;
    std::uint64_t sum = 0;

    static constexpr void resume(auto &ctx) noexcept
    {
        STATIC_CORO_V2_BEGIN(ctx)
        for (; ctx.i < 100; ++ctx.i)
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

struct explicit_value_work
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

struct fail_work
{
    static constexpr void resume(auto &ctx) noexcept
    {
        STATIC_CORO_V2_BEGIN(ctx)
        STATIC_CORO_V2_AWAIT(stdexec::just_error(
            std::make_exception_ptr(std::runtime_error("boom"))));
        STATIC_CORO_V2_RETURN_VALUE(0)
        STATIC_CORO_V2_END
    }
};

struct int_error_work
{
    static constexpr void resume(auto &ctx) noexcept
    {
        STATIC_CORO_V2_BEGIN(ctx)
        STATIC_CORO_V2_AWAIT(stdexec::just_error(42));
        STATIC_CORO_V2_RETURN_VALUE(0)
        STATIC_CORO_V2_END
    }
};

struct error_code_work
{
    static constexpr void resume(auto &ctx) noexcept
    {
        STATIC_CORO_V2_BEGIN(ctx)
        STATIC_CORO_V2_AWAIT(stdexec::just_error(
            std::make_error_code(std::errc::invalid_argument)));
        STATIC_CORO_V2_RETURN_VALUE(0)
        STATIC_CORO_V2_END
    }
};

struct custom_error_work
{
    static constexpr void resume(auto &ctx) noexcept
    {
        STATIC_CORO_V2_BEGIN(ctx)
        STATIC_CORO_V2_AWAIT(stdexec::just_error(custom_error{7}));
        STATIC_CORO_V2_RETURN_VALUE(0)
        STATIC_CORO_V2_END
    }
};

struct stop_work
{
    static constexpr void resume(auto &ctx) noexcept
    {
        STATIC_CORO_V2_BEGIN(ctx)
        STATIC_CORO_V2_AWAIT(stdexec::just_stopped());
        STATIC_CORO_V2_RETURN_VALUE(0)
        STATIC_CORO_V2_END
    }
};

struct no_await_work
{
    static constexpr void resume(auto &ctx) noexcept
    {
        STATIC_CORO_V2_BEGIN(ctx)
        STATIC_CORO_V2_RETURN_VALUE(7)
        STATIC_CORO_V2_END
    }
};

struct many_work
{
    std::uint64_t sum = 0;

    static constexpr void resume(auto &ctx) noexcept
    {
        STATIC_CORO_V2_BEGIN(ctx)
        STATIC_CORO_V2_AWAIT(stdexec::just());
        STATIC_CORO_V2_AWAIT(stdexec::just(1) |
                             stdexec::then([&ctx](int v) noexcept {
                                 ctx.sum += static_cast<std::uint64_t>(v);
                             }));
        STATIC_CORO_V2_AWAIT(
            stdexec::when_all(stdexec::just(2), stdexec::just(3)) |
            stdexec::then([&ctx](int a, int b) noexcept {
                ctx.sum += static_cast<std::uint64_t>(a + b);
            }));
        STATIC_CORO_V2_AWAIT(
            stdexec::starts_on(stdexec::inline_scheduler{}, stdexec::just(4)) |
            stdexec::then([&ctx](int v) noexcept {
                ctx.sum += static_cast<std::uint64_t>(v);
            }));
        STATIC_CORO_V2_AWAIT(stdexec::schedule(stdexec::inline_scheduler{}));
        STATIC_CORO_V2_AWAIT(stdexec::read_env(stdexec::get_stop_token) |
                             stdexec::then([](auto) noexcept {}));
        STATIC_CORO_V2_RETURN_VALUE(ctx.sum)
        STATIC_CORO_V2_END
    }
};

struct async_work
{
    deferred_control *control = nullptr;
    std::uint64_t value = 0;

    constexpr async_work() = default;
    constexpr explicit async_work(deferred_control *c) : control(c) {}

    static constexpr void resume(auto &ctx) noexcept
    {
        STATIC_CORO_V2_BEGIN(ctx)
        STATIC_CORO_V2_AWAIT(deferred_sender{ctx.control} |
                             stdexec::then([&ctx](int v) noexcept {
                                 ctx.value = static_cast<std::uint64_t>(v);
                             }));
        STATIC_CORO_V2_RETURN_VALUE(ctx.value)
        STATIC_CORO_V2_END
    }
};

struct outer_work
{
    std::uint64_t value = 0;

    static constexpr void resume(auto &ctx) noexcept
    {
        STATIC_CORO_V2_BEGIN(ctx)
        STATIC_CORO_V2_AWAIT(
            static_coro_v2::make_sender<sum_work, value_signatures>() |
            stdexec::then([&ctx](std::uint64_t v) noexcept {
                ctx.value = v;
            }));
        STATIC_CORO_V2_RETURN_VALUE(ctx.value + 1)
        STATIC_CORO_V2_END
    }
};

// A functor with deleted copy and move constructors. The sender must construct
// it in place from the constructor arguments passed to make_sender.
struct immovable_work
{
    int max = 100;
    int i = 0;
    std::uint64_t sum = 0;

    constexpr immovable_work() = default;
    constexpr explicit immovable_work(int m) : max(m) {}
    constexpr immovable_work(const immovable_work &) = delete;
    constexpr immovable_work(immovable_work &&) = delete;
    constexpr immovable_work &operator=(const immovable_work &) = delete;
    constexpr immovable_work &operator=(immovable_work &&) = delete;

    static constexpr void resume(auto &ctx) noexcept
    {
        STATIC_CORO_V2_BEGIN(ctx)
        for (; ctx.i < ctx.max; ++ctx.i)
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

static_assert(!std::is_move_constructible_v<immovable_work>);
static_assert(!std::is_copy_constructible_v<immovable_work>);

using sum_sender_t = decltype(
    static_coro_v2::make_sender<sum_work, value_signatures>());
static_assert(stdexec::sender<sum_sender_t>);

using composed_sender_t = decltype(
    std::declval<sum_sender_t>() | stdexec::then([](std::uint64_t v) noexcept {
        return v + 1;
    }));
static_assert(stdexec::sender<composed_sender_t>);

TEST(V2, Value)
{
    auto [sum] = stdexec::sync_wait(
                     static_coro_v2::make_sender<sum_work, value_signatures>())
                     .value();
    EXPECT_EQ(sum, 4950u);
}

TEST(V2, ExplicitCompletionSignatures)
{
    auto [sum] = stdexec::sync_wait(
                     static_coro_v2::make_sender<
                         explicit_value_work,
                         value_signatures>())
                     .value();
    EXPECT_EQ(sum, 45u);
}

TEST(V2, ImmovableFunctor)
{
    auto [sum] = stdexec::sync_wait(
                     static_coro_v2::make_sender<
                         immovable_work,
                         value_signatures>(10))
                     .value();
    EXPECT_EQ(sum, 45u);
}

TEST(V2, ExceptionError)
{
    try
    {
        (void)stdexec::sync_wait(
            static_coro_v2::make_sender<fail_work, fail_signatures>());
        FAIL() << "expected an exception";
    }
    catch (std::runtime_error const &e)
    {
        EXPECT_EQ(std::string(e.what()), "boom");
    }
}

TEST(V2, ArbitraryError)
{
    try
    {
        (void)stdexec::sync_wait(
            static_coro_v2::make_sender<int_error_work, int_error_signatures>());
        FAIL() << "expected an error";
    }
    catch (int e)
    {
        EXPECT_EQ(e, 42);
    }
}

TEST(V2, ErrorCode)
{
    try
    {
        (void)stdexec::sync_wait(
            static_coro_v2::make_sender<error_code_work, error_code_signatures>());
        FAIL() << "expected an error";
    }
    catch (std::system_error const &e)
    {
        EXPECT_EQ(e.code(), std::make_error_code(std::errc::invalid_argument));
    }
}

TEST(V2, CustomError)
{
    try
    {
        (void)stdexec::sync_wait(
            static_coro_v2::make_sender<custom_error_work, custom_error_signatures>());
        FAIL() << "expected an error";
    }
    catch (custom_error const &e)
    {
        EXPECT_EQ(e.code, 7);
    }
}

TEST(V2, Stopped)
{
    auto result = stdexec::sync_wait(
        static_coro_v2::make_sender<stop_work, stop_signatures>());
    EXPECT_FALSE(result.has_value());
}

TEST(V2, NoAwait)
{
    auto [value] = stdexec::sync_wait(
                       static_coro_v2::make_sender<no_await_work, int_signatures>())
                       .value();
    EXPECT_EQ(value, 7);
}

TEST(V2, ManyAwaitTypes)
{
    auto [value] = stdexec::sync_wait(
                       static_coro_v2::make_sender<many_work, value_signatures>())
                       .value();
    EXPECT_EQ(value, 10u);
}

TEST(V2, AsyncValue)
{
    auto control = std::make_shared<deferred_control>();
    record out;
    auto op = stdexec::connect(
        static_coro_v2::make_sender<async_work, async_signatures>(control.get()),
        recording_receiver{&out, {}});

    stdexec::start(op);
    EXPECT_EQ(out.k, record::kind::none);

    control->complete_value();

    ASSERT_EQ(out.k, record::kind::value);
    EXPECT_EQ(out.value, 42u);
}

TEST(V2, StopTokenForwarding)
{
    std::stop_source source;
    auto control = std::make_shared<deferred_control>();
    record out;
    auto op = stdexec::connect(
        static_coro_v2::make_sender<async_work, async_signatures>(control.get()),
        recording_receiver{&out, source.get_token()});

    stdexec::start(op);
    source.request_stop();
    EXPECT_TRUE(control->seen_token.stop_requested());

    control->complete_stopped();
    EXPECT_EQ(out.k, record::kind::stopped);
}

TEST(V2, Composition)
{
    auto [value] = stdexec::sync_wait(
                       static_coro_v2::make_sender<sum_work, value_signatures>() |
                       stdexec::then([](std::uint64_t v) noexcept {
                           return v + 1;
                       }))
                       .value();
    EXPECT_EQ(value, 4951u);

    auto [a, b] = stdexec::sync_wait(
                      stdexec::when_all(
                          static_coro_v2::make_sender<sum_work, value_signatures>(),
                          static_coro_v2::make_sender<sum_work, value_signatures>()))
                      .value();
    EXPECT_EQ(a, 4950u);
    EXPECT_EQ(b, 4950u);
}

TEST(V2, Nested)
{
    auto [value] = stdexec::sync_wait(
                       static_coro_v2::make_sender<outer_work, value_signatures>())
                       .value();
    EXPECT_EQ(value, 4951u);
}

TEST(V2, StatelessLambda)
{
    auto sndr = static_coro_v2::make_sender_with_context<
        std::tuple<>,
        value_signatures>(
        [](auto &ctx) constexpr noexcept
        {
            STATIC_CORO_V2_BEGIN(ctx)
            STATIC_CORO_V2_AWAIT(stdexec::just(1));
            STATIC_CORO_V2_RETURN_VALUE(std::uint64_t{7})
            STATIC_CORO_V2_END
        });

    auto [value] = stdexec::sync_wait(std::move(sndr)).value();
    EXPECT_EQ(value, 7u);
}

TEST(V2, ContextLambda)
{
    auto sndr = static_coro_v2::make_sender_with_context<
        std::tuple<int, int, std::uint64_t>,
        value_signatures>(
        [](auto &ctx) constexpr noexcept
        {
            auto &[i, max, sum] = ctx.context();
            STATIC_CORO_V2_BEGIN(ctx)
            for (; i < max; ++i)
            {
                STATIC_CORO_V2_AWAIT(stdexec::just(i + 1) |
                                     stdexec::then([&](int x) noexcept {
                                         sum += static_cast<std::uint64_t>(x);
                                     }));
            }
            STATIC_CORO_V2_RETURN_VALUE(sum)
            STATIC_CORO_V2_END
        },
        0, 10, 0);

    auto [sum] = stdexec::sync_wait(std::move(sndr)).value();
    EXPECT_EQ(sum, 55u);
}

struct context_state
{
    int max = 0;
    int i = 0;
    std::uint64_t sum = 0;

    constexpr context_state() = default;
    constexpr explicit context_state(int m) : max(m) {}
    constexpr context_state(const context_state &) = delete;
    constexpr context_state(context_state &&) = delete;
    constexpr context_state &operator=(const context_state &) = delete;
    constexpr context_state &operator=(context_state &&) = delete;
};

TEST(V2, ContextImmovableStruct)
{
    auto sndr = static_coro_v2::make_sender_with_context<
        context_state,
        value_signatures>(
        [](auto &ctx) constexpr noexcept
        {
            auto &state = ctx.context();
            STATIC_CORO_V2_BEGIN(ctx)
            for (; state.i < state.max; ++state.i)
            {
                STATIC_CORO_V2_AWAIT(stdexec::just(state.i + 1) |
                                     stdexec::then([&](int x) noexcept {
                                         state.sum += static_cast<std::uint64_t>(x);
                                     }));
            }
            STATIC_CORO_V2_RETURN_VALUE(state.sum)
            STATIC_CORO_V2_END
        },
        10);

    auto [sum] = stdexec::sync_wait(std::move(sndr)).value();
    EXPECT_EQ(sum, 55u);
}

} // namespace
