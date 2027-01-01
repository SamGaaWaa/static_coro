#include "test_support.hpp"

#include <static_coro.hpp>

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

using value_signatures = static_coro::completion_signatures<
    stdexec::set_value_t(std::uint64_t)
#if !STATIC_CORO_USE_INPLACE_STORAGE
    ,
    stdexec::set_error_t(std::exception_ptr)
#endif
    >;

using int_signatures = static_coro::completion_signatures<
    stdexec::set_value_t(int)>;

using fail_signatures = static_coro::completion_signatures<
    stdexec::set_value_t(int),
    stdexec::set_error_t(std::exception_ptr)>;

using int_error_signatures = static_coro::completion_signatures<
    stdexec::set_value_t(int),
    stdexec::set_error_t(int)>;

using error_code_signatures = static_coro::completion_signatures<
    stdexec::set_value_t(int),
    stdexec::set_error_t(std::error_code)>;

struct custom_error
{
    int code;
};

using custom_error_signatures = static_coro::completion_signatures<
    stdexec::set_value_t(int),
    stdexec::set_error_t(custom_error)>;

using stop_signatures = static_coro::completion_signatures<
    stdexec::set_value_t(int),
    stdexec::set_stopped_t()>;

using async_signatures = static_coro::completion_signatures<
    stdexec::set_value_t(std::uint64_t),
    stdexec::set_error_t(std::exception_ptr),
    stdexec::set_stopped_t()>;

struct sum_work
{
    int i = 0;
    std::uint64_t sum = 0;

    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        for (; ctx.i < 100; ++ctx.i)
        {
            STATIC_CORO_AWAIT(stdexec::just(ctx.i) |
                                 stdexec::then([&ctx](int v) noexcept {
                                     ctx.sum += static_cast<std::uint64_t>(v);
                                 }));
        }
        STATIC_CORO_RETURN_VALUE(ctx.sum)
        STATIC_CORO_END
    }
};

struct explicit_value_work
{
    int i = 0;
    std::uint64_t sum = 0;

    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        for (; ctx.i < 10; ++ctx.i)
        {
            STATIC_CORO_AWAIT(stdexec::just(ctx.i) |
                                 stdexec::then([&ctx](int v) noexcept {
                                     ctx.sum += static_cast<std::uint64_t>(v);
                                 }));
        }
        STATIC_CORO_RETURN_VALUE(ctx.sum)
        STATIC_CORO_END
    }
};

struct fail_work
{
    static constexpr auto resume(auto &ctx)
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_AWAIT(stdexec::just_error(
            std::make_exception_ptr(std::runtime_error("boom"))));
        STATIC_CORO_RETURN_VALUE(0)
        STATIC_CORO_END
    }
};

struct noexcept_fail_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_AWAIT(stdexec::just_error(
            std::make_exception_ptr(std::runtime_error("noexcept"))));
        STATIC_CORO_RETURN_VALUE(0)
        STATIC_CORO_END
    }
};

struct int_error_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_AWAIT(stdexec::just_error(42));
        STATIC_CORO_RETURN_VALUE(0)
        STATIC_CORO_END
    }
};

struct error_code_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_AWAIT(stdexec::just_error(
            std::make_error_code(std::errc::invalid_argument)));
        STATIC_CORO_RETURN_VALUE(0)
        STATIC_CORO_END
    }
};

struct custom_error_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_AWAIT(stdexec::just_error(custom_error{7}));
        STATIC_CORO_RETURN_VALUE(0)
        STATIC_CORO_END
    }
};

struct stop_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_AWAIT(stdexec::just_stopped());
        STATIC_CORO_RETURN_VALUE(0)
        STATIC_CORO_END
    }
};

struct no_await_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_RETURN_VALUE(7)
        STATIC_CORO_END
    }
};

struct many_work
{
    std::uint64_t sum = 0;

    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_AWAIT(stdexec::just());
        STATIC_CORO_AWAIT(stdexec::just(1) |
                             stdexec::then([&ctx](int v) noexcept {
                                 ctx.sum += static_cast<std::uint64_t>(v);
                             }));
        STATIC_CORO_AWAIT(
            stdexec::when_all(stdexec::just(2), stdexec::just(3)) |
            stdexec::then([&ctx](int a, int b) noexcept {
                ctx.sum += static_cast<std::uint64_t>(a + b);
            }));
        STATIC_CORO_AWAIT(
            stdexec::starts_on(stdexec::inline_scheduler{}, stdexec::just(4)) |
            stdexec::then([&ctx](int v) noexcept {
                ctx.sum += static_cast<std::uint64_t>(v);
            }));
        STATIC_CORO_AWAIT(stdexec::schedule(stdexec::inline_scheduler{}));
        STATIC_CORO_AWAIT(stdexec::read_env(stdexec::get_stop_token) |
                             stdexec::then([](auto) noexcept {}));
        STATIC_CORO_RETURN_VALUE(ctx.sum)
        STATIC_CORO_END
    }
};

struct async_work
{
    deferred_control *control = nullptr;
    std::uint64_t value = 0;

    constexpr async_work() = default;
    constexpr explicit async_work(deferred_control *c) : control(c) {}

    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_AWAIT(deferred_sender{ctx.control} |
                             stdexec::then([&ctx](int v) noexcept {
                                 ctx.value = static_cast<std::uint64_t>(v);
                             }));
        STATIC_CORO_RETURN_VALUE(ctx.value)
        STATIC_CORO_END
    }
};

struct outer_work
{
    std::uint64_t value = 0;

    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_AWAIT(
            static_coro::make_sender<sum_work, value_signatures>() |
            stdexec::then([&ctx](std::uint64_t v) noexcept {
                ctx.value = v;
            }));
        STATIC_CORO_RETURN_VALUE(ctx.value + 1)
        STATIC_CORO_END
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

    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        for (; ctx.i < ctx.max; ++ctx.i)
        {
            STATIC_CORO_AWAIT(stdexec::just(ctx.i) |
                                 stdexec::then([&ctx](int v) noexcept {
                                     ctx.sum += static_cast<std::uint64_t>(v);
                                 }));
        }
        STATIC_CORO_RETURN_VALUE(ctx.sum)
        STATIC_CORO_END
    }
};

static_assert(!std::is_move_constructible_v<immovable_work>);
static_assert(!std::is_copy_constructible_v<immovable_work>);

using sum_sender_t = decltype(
    static_coro::make_sender<sum_work, value_signatures>());
static_assert(stdexec::sender<sum_sender_t>);

using composed_sender_t = decltype(
    std::declval<sum_sender_t>() | stdexec::then([](std::uint64_t v) noexcept {
        return v + 1;
    }));
static_assert(stdexec::sender<composed_sender_t>);

TEST(StaticCoro, Value)
{
    auto [sum] = stdexec::sync_wait(
                     static_coro::make_sender<sum_work, value_signatures>())
                     .value();
    EXPECT_EQ(sum, 4950u);
}

TEST(StaticCoro, ExplicitCompletionSignatures)
{
    auto [sum] = stdexec::sync_wait(
                     static_coro::make_sender<
                         explicit_value_work,
                         value_signatures>())
                     .value();
    EXPECT_EQ(sum, 45u);
}

TEST(StaticCoro, ImmovableFunctor)
{
    auto [sum] = stdexec::sync_wait(
                     static_coro::make_sender<
                         immovable_work,
                         value_signatures>(10))
                     .value();
    EXPECT_EQ(sum, 45u);
}

TEST(StaticCoro, ExceptionError)
{
    try
    {
        (void)stdexec::sync_wait(
            static_coro::make_sender<fail_work, fail_signatures>());
        FAIL() << "expected an exception";
    }
    catch (std::runtime_error const &e)
    {
        EXPECT_EQ(std::string(e.what()), "boom");
    }
}

TEST(StaticCoro, ArbitraryError)
{
    try
    {
        (void)stdexec::sync_wait(
            static_coro::make_sender<int_error_work, int_error_signatures>());
        FAIL() << "expected an error";
    }
    catch (int e)
    {
        EXPECT_EQ(e, 42);
    }
}

TEST(StaticCoro, ErrorCode)
{
    try
    {
        (void)stdexec::sync_wait(
            static_coro::make_sender<error_code_work, error_code_signatures>());
        FAIL() << "expected an error";
    }
    catch (std::system_error const &e)
    {
        EXPECT_EQ(e.code(), std::make_error_code(std::errc::invalid_argument));
    }
}

TEST(StaticCoro, CustomError)
{
    try
    {
        (void)stdexec::sync_wait(
            static_coro::make_sender<custom_error_work, custom_error_signatures>());
        FAIL() << "expected an error";
    }
    catch (custom_error const &e)
    {
        EXPECT_EQ(e.code, 7);
    }
}

TEST(StaticCoro, Stopped)
{
    auto result = stdexec::sync_wait(
        static_coro::make_sender<stop_work, stop_signatures>());
    EXPECT_FALSE(result.has_value());
}

TEST(StaticCoro, NoAwait)
{
    auto [value] = stdexec::sync_wait(
                       static_coro::make_sender<no_await_work, int_signatures>())
                       .value();
    EXPECT_EQ(value, 7);
}

TEST(StaticCoro, ManyAwaitTypes)
{
    auto [value] = stdexec::sync_wait(
                       static_coro::make_sender<many_work, value_signatures>())
                       .value();
    EXPECT_EQ(value, 10u);
}

TEST(StaticCoro, AsyncValue)
{
    auto control = std::make_shared<deferred_control>();
    record out;
    auto op = stdexec::connect(
        static_coro::make_sender<async_work, async_signatures>(control.get()),
        recording_receiver{&out, {}});

    stdexec::start(op);
    EXPECT_EQ(out.k, record::kind::none);

    control->complete_value();

    ASSERT_EQ(out.k, record::kind::value);
    EXPECT_EQ(out.value, 42u);
}

TEST(StaticCoro, StopTokenForwarding)
{
    std::stop_source source;
    auto control = std::make_shared<deferred_control>();
    record out;
    auto op = stdexec::connect(
        static_coro::make_sender<async_work, async_signatures>(control.get()),
        recording_receiver{&out, source.get_token()});

    stdexec::start(op);
    source.request_stop();
    EXPECT_TRUE(control->seen_token.stop_requested());

    control->complete_stopped();
    EXPECT_EQ(out.k, record::kind::stopped);
}

TEST(StaticCoro, Composition)
{
    auto [value] = stdexec::sync_wait(
                       static_coro::make_sender<sum_work, value_signatures>() |
                       stdexec::then([](std::uint64_t v) noexcept {
                           return v + 1;
                       }))
                       .value();
    EXPECT_EQ(value, 4951u);

    auto [a, b] = stdexec::sync_wait(
                      stdexec::when_all(
                          static_coro::make_sender<sum_work, value_signatures>(),
                          static_coro::make_sender<sum_work, value_signatures>()))
                      .value();
    EXPECT_EQ(a, 4950u);
    EXPECT_EQ(b, 4950u);
}

TEST(StaticCoro, CompositionEmplacesOperationState)
{
    auto [value] = stdexec::sync_wait(
                       stdexec::continues_on(
                           static_coro::make_sender<sum_work, value_signatures>(),
                           stdexec::inline_scheduler{}))
                       .value();
    EXPECT_EQ(value, 4950u);

    auto [let_value] = stdexec::sync_wait(
                           stdexec::let_value(
                               static_coro::make_sender<sum_work, value_signatures>(),
                               [](std::uint64_t v) noexcept {
                                   return stdexec::just(v + 1);
                               }))
                           .value();
    EXPECT_EQ(let_value, 4951u);
}

TEST(StaticCoro, Nested)
{
    auto [value] = stdexec::sync_wait(
                       static_coro::make_sender<outer_work, value_signatures>())
                       .value();
    EXPECT_EQ(value, 4951u);
}

TEST(StaticCoro, StatelessLambda)
{
    auto sndr = static_coro::make_sender_with_context<
        std::tuple<>,
        value_signatures>(
        [](auto &ctx) constexpr noexcept
        {
            STATIC_CORO_BEGIN(ctx)
            STATIC_CORO_AWAIT(stdexec::just(1));
            STATIC_CORO_RETURN_VALUE(std::uint64_t{7})
            STATIC_CORO_END
        });

    auto [value] = stdexec::sync_wait(std::move(sndr)).value();
    EXPECT_EQ(value, 7u);
}

struct local_var_work
{
    int max = 0;

    constexpr local_var_work() = default;
    constexpr explicit local_var_work(int m) : max(m) {}

    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx,
            (int, i, ctx.max / 2),
            (int, j, ctx.i + 1),
            (std::uint64_t, sum, 0))
        for (; ctx.i < ctx.max; ++ctx.i)
        {
            STATIC_CORO_AWAIT(stdexec::just(ctx.i + 1) |
                              stdexec::then([&](int v) noexcept {
                                  ctx.sum += static_cast<std::uint64_t>(v);
                              }));
        }
        STATIC_CORO_RETURN_VALUE(ctx.sum + static_cast<std::uint64_t>(ctx.j))
        STATIC_CORO_END
    }
};

TEST(StaticCoro, LocalVariables)
{
    auto [value] = stdexec::sync_wait(
                       static_coro::make_sender<local_var_work, value_signatures>(6))
                       .value();
    EXPECT_EQ(value, 19u);
}

TEST(StaticCoro, LocalVariablesInContextLambda)
{
    auto sndr = static_coro::make_sender_with_context<
        std::tuple<int>,
        value_signatures>(
        [](auto &ctx) constexpr noexcept
        {
            auto &max = std::get<0>(ctx.context());
            STATIC_CORO_BEGIN(ctx,
                (int, i, 0),
                (std::uint64_t, sum, 0))
            for (; ctx.i < max; ++ctx.i)
            {
                STATIC_CORO_AWAIT(stdexec::just(ctx.i + 1) |
                                  stdexec::then([&](int v) noexcept {
                                      ctx.sum += static_cast<std::uint64_t>(v);
                                  }));
            }
            STATIC_CORO_RETURN_VALUE(ctx.sum)
            STATIC_CORO_END
        },
        5);

    auto [value] = stdexec::sync_wait(std::move(sndr)).value();
    EXPECT_EQ(value, 15u);
}

struct local_pair_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx,
            ((std::pair<int, int>), p, 3, 4),
            (std::uint64_t, sum, 0))
        STATIC_CORO_AWAIT(stdexec::just());
        STATIC_CORO_RETURN_VALUE(
            ctx.sum + static_cast<std::uint64_t>(ctx.p.first + ctx.p.second))
        STATIC_CORO_END
    }
};

TEST(StaticCoro, LocalVariablesWithCommaInType)
{
    auto [value] = stdexec::sync_wait(
                       static_coro::make_sender<local_pair_work,
                                                value_signatures>())
                       .value();
    EXPECT_EQ(value, 7u);
}

TEST(StaticCoro, ContextlessLambda)
{
    auto sndr = static_coro::make_sender_with_context<value_signatures>(
        [](auto &ctx) constexpr noexcept
        {
            STATIC_CORO_BEGIN(ctx)
            STATIC_CORO_RETURN_VALUE(std::uint64_t{7})
            STATIC_CORO_END
        });
    auto [value] = stdexec::sync_wait(std::move(sndr)).value();
    EXPECT_EQ(value, 7u);
}

TEST(StaticCoro, ContextlessLambdaWithLocalVariables)
{
    auto sndr = static_coro::make_sender_with_context<value_signatures>(
        [](auto &ctx) noexcept
        {
            STATIC_CORO_BEGIN(ctx,
                (int, i, 0),
                (int, max, 10),
                (std::uint64_t, sum, 0))
            for (; ctx.i < ctx.max; ++ctx.i)
            {
                STATIC_CORO_AWAIT(stdexec::just(ctx.i + 1) |
                                  stdexec::then([&](int x) noexcept {
                                      ctx.sum += static_cast<std::uint64_t>(x);
                                  }));
            }
            STATIC_CORO_RETURN_VALUE(ctx.sum)
            STATIC_CORO_END
        });
    auto [value] = stdexec::sync_wait(std::move(sndr)).value();
    EXPECT_EQ(value, 55u);
}

struct single_local_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx, (int, value, 42))
        STATIC_CORO_AWAIT(stdexec::just());
        STATIC_CORO_RETURN_VALUE(static_cast<std::uint64_t>(ctx.value))
        STATIC_CORO_END
    }
};

TEST(StaticCoro, SingleLocalVariable)
{
    auto [value] = stdexec::sync_wait(
                       static_coro::make_sender<single_local_work,
                                                value_signatures>())
                       .value();
    EXPECT_EQ(value, 42u);
}

struct local_raii_t
{
    int *constructed;
    int *destroyed;

    local_raii_t(int *c, int *d) : constructed(c), destroyed(d)
    {
        if (constructed)
            ++*constructed;
    }

    constexpr ~local_raii_t()
    {
        if (destroyed)
            ++*destroyed;
    }
};

struct local_dtor_work
{
    int *constructed = nullptr;
    int *destroyed = nullptr;

    constexpr local_dtor_work() = default;
    constexpr local_dtor_work(int *c, int *d)
        : constructed(c), destroyed(d)
    {
    }

    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx,
            (local_raii_t, guard, ctx.constructed, ctx.destroyed),
            (int, value, 5))
        STATIC_CORO_AWAIT(stdexec::just());
        STATIC_CORO_RETURN_VALUE(ctx.value)
        STATIC_CORO_END
    }
};

struct int_capture_receiver
{
    using receiver_concept = stdexec::receiver_tag;

    int *value = nullptr;

    void set_value(int v) noexcept { *value = v; }
    auto get_env() const noexcept { return stdexec::env<>{}; }
};

int runtime_seed(int x) noexcept
{
    return x * 2 + 1;
}

struct non_constexpr_init_work
{
    int seed = 0;

    constexpr non_constexpr_init_work() = default;
    constexpr explicit non_constexpr_init_work(int s) : seed(s) {}

    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx,
            (int, value, runtime_seed(ctx.seed)),
            (std::uint64_t, sum, 0))
        STATIC_CORO_AWAIT(stdexec::just());
        STATIC_CORO_RETURN_VALUE(
            ctx.sum + static_cast<std::uint64_t>(ctx.value))
        STATIC_CORO_END
    }
};

TEST(StaticCoro, LocalVariablesNonConstexprInitializer)
{
    auto [value] = stdexec::sync_wait(
                       static_coro::make_sender<
                           non_constexpr_init_work,
                           value_signatures>(20))
                       .value();
    EXPECT_EQ(value, 41u);
}

TEST(StaticCoro, LocalVariablesLifetime)
{
    int constructed = 0;
    int destroyed = 0;
    int value = 0;
    {
        auto sndr = static_coro::make_sender<
            local_dtor_work, int_signatures>(&constructed, &destroyed);
        auto op = stdexec::connect(
            std::move(sndr), int_capture_receiver{&value});
        EXPECT_EQ(constructed, 1);
        EXPECT_EQ(destroyed, 0);
        stdexec::start(op);
        EXPECT_EQ(value, 5);
        EXPECT_EQ(constructed, 1);
        EXPECT_EQ(destroyed, 0);
    }
    EXPECT_EQ(destroyed, 1);
}

TEST(StaticCoro, ContextLambda)
{
    auto sndr = static_coro::make_sender_with_context<
        std::tuple<int, int, std::uint64_t>,
        value_signatures>(
        [](auto &ctx) constexpr noexcept
        {
            auto &[i, max, sum] = ctx.context();
            STATIC_CORO_BEGIN(ctx)
            for (; i < max; ++i)
            {
                STATIC_CORO_AWAIT(stdexec::just(i + 1) |
                                     stdexec::then([&](int x) noexcept {
                                         sum += static_cast<std::uint64_t>(x);
                                     }));
            }
            STATIC_CORO_RETURN_VALUE(sum)
            STATIC_CORO_END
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

TEST(StaticCoro, ContextImmovableStruct)
{
    auto sndr = static_coro::make_sender_with_context<
        context_state,
        value_signatures>(
        [](auto &ctx) constexpr noexcept
        {
            auto &state = ctx.context();
            STATIC_CORO_BEGIN(ctx)
            for (; state.i < state.max; ++state.i)
            {
                STATIC_CORO_AWAIT(stdexec::just(state.i + 1) |
                                     stdexec::then([&](int x) noexcept {
                                         state.sum += static_cast<std::uint64_t>(x);
                                     }));
            }
            STATIC_CORO_RETURN_VALUE(state.sum)
            STATIC_CORO_END
        },
        10);

    auto [sum] = stdexec::sync_wait(std::move(sndr)).value();
    EXPECT_EQ(sum, 55u);
}

using throwing_signatures = static_coro::completion_signatures<
    stdexec::set_value_t(int),
    stdexec::set_error_t(std::exception_ptr)>;

struct throw_before_await_work
{
    static constexpr auto resume(auto &ctx)
    {
        STATIC_CORO_BEGIN(ctx)
        throw std::runtime_error("before await");
        STATIC_CORO_RETURN_VALUE(0)
        STATIC_CORO_END
    }
};

struct throw_after_await_work
{
    static constexpr auto resume(auto &ctx)
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_AWAIT(stdexec::just(1));
        throw std::runtime_error("after await");
        STATIC_CORO_RETURN_VALUE(0)
        STATIC_CORO_END
    }
};

TEST(StaticCoro, ThrowingResumeBeforeAwaitPropagates)
{
    try
    {
        (void)stdexec::sync_wait(
            static_coro::make_sender<throw_before_await_work, throwing_signatures>());
        FAIL() << "expected an exception";
    }
    catch (std::runtime_error const &e)
    {
        EXPECT_EQ(std::string(e.what()), "before await");
    }
}

TEST(StaticCoro, ThrowingResumeAfterAwaitPropagates)
{
    try
    {
        (void)stdexec::sync_wait(
            static_coro::make_sender<throw_after_await_work, throwing_signatures>());
        FAIL() << "expected an exception";
    }
    catch (std::runtime_error const &e)
    {
        EXPECT_EQ(std::string(e.what()), "after await");
    }
}

TEST(StaticCoro, ContextLambdaThrowPropagates)
{
    auto sndr = static_coro::make_sender_with_context<
        std::tuple<>,
        throwing_signatures>(
        [](auto &ctx) constexpr
        {
            STATIC_CORO_BEGIN(ctx)
            throw std::runtime_error("context");
            STATIC_CORO_RETURN_VALUE(0)
            STATIC_CORO_END
        });

    try
    {
        (void)stdexec::sync_wait(std::move(sndr));
        FAIL() << "expected an exception";
    }
    catch (std::runtime_error const &e)
    {
        EXPECT_EQ(std::string(e.what()), "context");
    }
}

struct value_only_receiver
{
    using receiver_concept = stdexec::receiver_tag;

    int *value = nullptr;

    void set_value(int v) noexcept
    {
        if (value)
            *value = v;
    }

    void set_stopped() noexcept {}
    auto get_env() const noexcept { return stdexec::env<>{}; }
};

struct int_error_receiver
{
    using receiver_concept = stdexec::receiver_tag;

    int *error = nullptr;

    void set_value(int) noexcept {}
    void set_error(int e) noexcept
    {
        if (error)
            *error = e;
    }
    void set_stopped() noexcept {}
    auto get_env() const noexcept { return stdexec::env<>{}; }
};

TEST(StaticCoro, NoexceptResumeAllowsValueOnlyReceiver)
{
    int value = 0;
    auto op = stdexec::connect(
        static_coro::make_sender<no_await_work, int_signatures>(),
        value_only_receiver{&value});
    stdexec::start(op);
    EXPECT_EQ(value, 7);
}

TEST(StaticCoro, NoexceptResumeAllowsNonExceptionErrorWithoutExceptionPtrReceiver)
{
    int error = 0;
    auto op = stdexec::connect(
        static_coro::make_sender<int_error_work, int_error_signatures>(),
        int_error_receiver{&error});
    stdexec::start(op);
    EXPECT_EQ(error, 42);
}

TEST(StaticCoro, NoexceptContextLambdaAllowsValueOnlyReceiver)
{
    int value = 0;
    auto sndr = static_coro::make_sender_with_context<
        std::tuple<>,
        int_signatures>(
        [](auto &ctx) constexpr noexcept
        {
            STATIC_CORO_BEGIN(ctx)
            STATIC_CORO_RETURN_VALUE(11)
            STATIC_CORO_END
        });
    auto op = stdexec::connect(std::move(sndr), value_only_receiver{&value});
    stdexec::start(op);
    EXPECT_EQ(value, 11);
}

TEST(StaticCoro, NoexceptContextlessLambdaAllowsValueOnlyReceiver)
{
    int value = 0;
    auto sndr = static_coro::make_sender_with_context<int_signatures>(
        [](auto &ctx) constexpr noexcept
        {
            STATIC_CORO_BEGIN(ctx)
            STATIC_CORO_RETURN_VALUE(13)
            STATIC_CORO_END
        });
    auto op = stdexec::connect(std::move(sndr), value_only_receiver{&value});
    stdexec::start(op);
    EXPECT_EQ(value, 13);
}

struct seeded_receiver
{
    using receiver_concept = stdexec::receiver_tag;

    int seed = 0;
    int *out = nullptr;

    void set_value(int v) noexcept
    {
        if (out)
            *out = v;
    }

    auto get_env() const noexcept { return stdexec::env<>{}; }
};

struct receiver_init_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx, (int, value, ctx.get_receiver().seed))
        STATIC_CORO_RETURN_VALUE(ctx.value)
        STATIC_CORO_END
    }
};

TEST(StaticCoro, GetReceiverInLocalInitializer)
{
    int value = 0;
    auto op = stdexec::connect(
        static_coro::make_sender<receiver_init_work, int_signatures>(),
        seeded_receiver{41, &value});
    stdexec::start(op);
    EXPECT_EQ(value, 41);
}

struct receiver_access_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        auto &receiver = ctx.get_receiver();
        STATIC_CORO_RETURN_VALUE(receiver.seed)
        STATIC_CORO_END
    }
};

TEST(StaticCoro, GetReceiver)
{
    int value = 0;
    auto op = stdexec::connect(
        static_coro::make_sender<receiver_access_work, int_signatures>(),
        seeded_receiver{42, &value});
    stdexec::start(op);
    EXPECT_EQ(value, 42);
}

struct await_into_single_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx, (int, value, 0))
        STATIC_CORO_AWAIT_INTO(ctx.value, stdexec::just(42));
        STATIC_CORO_RETURN_VALUE(ctx.value)
        STATIC_CORO_END
    }
};

TEST(StaticCoro, AwaitIntoSingleTarget)
{
    auto [value] = stdexec::sync_wait(
                       static_coro::make_sender<await_into_single_work,
                                                int_signatures>())
                       .value();
    EXPECT_EQ(value, 42);
}

struct await_into_multi_work
{
    int a = 0;
    int b = 0;

    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_AWAIT_INTO((ctx.a, ctx.b), stdexec::just(3, 4));
        STATIC_CORO_RETURN_VALUE(ctx.a + ctx.b)
        STATIC_CORO_END
    }
};

TEST(StaticCoro, AwaitIntoMultipleTargets)
{
    auto [value] = stdexec::sync_wait(
                       static_coro::make_sender<await_into_multi_work,
                                                int_signatures>())
                       .value();
    EXPECT_EQ(value, 7);
}

struct await_into_piped_work
{
    int value = 0;

    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_AWAIT_INTO(
            ctx.value,
            stdexec::just(40) |
                stdexec::then([](int v) noexcept { return v + 2; }));
        STATIC_CORO_RETURN_VALUE(ctx.value)
        STATIC_CORO_END
    }
};

TEST(StaticCoro, AwaitIntoSingleTargetWithPipedSender)
{
    auto [value] = stdexec::sync_wait(
                       static_coro::make_sender<await_into_piped_work,
                                                int_signatures>())
                       .value();
    EXPECT_EQ(value, 42);
}

struct return_sender_value_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_RETURN_SENDER(stdexec::just(42));
        STATIC_CORO_END
    }
};

TEST(StaticCoro, ReturnSenderValue)
{
    auto [value] = stdexec::sync_wait(
                       static_coro::make_sender<return_sender_value_work,
                                                int_signatures>())
                       .value();
    EXPECT_EQ(value, 42);
}

using empty_value_signatures = static_coro::completion_signatures<
    stdexec::set_value_t()>;

struct return_sender_empty_value_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_RETURN_SENDER(stdexec::just());
        STATIC_CORO_END
    }
};

struct empty_value_receiver
{
    using receiver_concept = stdexec::receiver_tag;

    int *called = nullptr;

    void set_value() noexcept { *called = 1; }
    auto get_env() const noexcept { return stdexec::env<>{}; }
};

TEST(StaticCoro, ReturnSenderEmptyValue)
{
    int called = 0;
    auto op = stdexec::connect(
        static_coro::make_sender<return_sender_empty_value_work,
                                 empty_value_signatures>(),
        empty_value_receiver{&called});
    stdexec::start(op);
    EXPECT_EQ(called, 1);
}

struct return_sender_error_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_RETURN_SENDER(stdexec::just_error(42));
        STATIC_CORO_END
    }
};

TEST(StaticCoro, ReturnSenderError)
{
    int error = 0;
    auto op = stdexec::connect(
        static_coro::make_sender<return_sender_error_work,
                                 int_error_signatures>(),
        int_error_receiver{&error});
    stdexec::start(op);
    EXPECT_EQ(error, 42);
}

struct return_sender_stop_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_RETURN_SENDER(stdexec::just_stopped());
        STATIC_CORO_END
    }
};

TEST(StaticCoro, ReturnSenderStopped)
{
    record out;
    auto op = stdexec::connect(
        static_coro::make_sender<return_sender_stop_work, stop_signatures>(),
        recording_receiver{&out, {}});
    stdexec::start(op);
    EXPECT_EQ(out.k, record::kind::stopped);
}

struct return_sender_async_work
{
    deferred_control *control = nullptr;

    constexpr return_sender_async_work() = default;
    constexpr explicit return_sender_async_work(deferred_control *c)
        : control(c)
    {
    }

    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_RETURN_SENDER(deferred_sender{ctx.control});
        STATIC_CORO_END
    }
};

TEST(StaticCoro, ReturnSenderAsync)
{
    record out;
    deferred_control control;
    auto op = stdexec::connect(
        static_coro::make_sender<return_sender_async_work, async_signatures>(
            &control),
        recording_receiver{&out, {}});
    stdexec::start(op);
    ASSERT_TRUE(control.complete_value);
    control.complete_value();
    EXPECT_EQ(out.k, record::kind::value);
    EXPECT_EQ(out.value, 42u);
}

struct return_sender_after_await_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx, (int, base, 40))
        STATIC_CORO_AWAIT(stdexec::just());
        STATIC_CORO_RETURN_SENDER(stdexec::just(ctx.base + 2));
        STATIC_CORO_END
    }
};

TEST(StaticCoro, ReturnSenderAfterAwait)
{
    auto [value] = stdexec::sync_wait(
                       static_coro::make_sender<return_sender_after_await_work,
                                                int_signatures>())
                       .value();
    EXPECT_EQ(value, 42);
}

struct return_sender_branch_work
{
    bool first = true;

    constexpr return_sender_branch_work() = default;
    constexpr explicit return_sender_branch_work(bool f) : first(f) {}

    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        if (ctx.first)
            STATIC_CORO_RETURN_SENDER(stdexec::just(1));
        STATIC_CORO_RETURN_SENDER(stdexec::just(2));
        STATIC_CORO_END
    }
};

TEST(StaticCoro, ReturnSenderBranches)
{
    auto [first] = stdexec::sync_wait(
                       static_coro::make_sender<return_sender_branch_work,
                                                int_signatures>(true))
                       .value();
    EXPECT_EQ(first, 1);

    auto [second] = stdexec::sync_wait(
                        static_coro::make_sender<return_sender_branch_work,
                                                 int_signatures>(false))
                        .value();
    EXPECT_EQ(second, 2);
}

struct return_sender_exception_work
{
    static constexpr auto resume(auto &ctx)
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_RETURN_SENDER(stdexec::just_error(
            std::make_exception_ptr(std::runtime_error("return sender"))));
        STATIC_CORO_END
    }
};

TEST(StaticCoro, ReturnSenderExceptionPropagates)
{
    try
    {
        (void)stdexec::sync_wait(
            static_coro::make_sender<return_sender_exception_work,
                                     throwing_signatures>());
        FAIL() << "expected an exception";
    }
    catch (std::runtime_error const &e)
    {
        EXPECT_EQ(std::string(e.what()), "return sender");
    }
}

struct delete_control
{
    void *op = nullptr;
    void (*destroy)(void *) noexcept = nullptr;
};

struct self_deleting_receiver
{
    using receiver_concept = stdexec::receiver_tag;

    int *value = nullptr;
    delete_control *control = nullptr;

    void set_value(int v) noexcept
    {
        *value = v;
        auto *c = control;
        c->destroy(c->op);
    }

    auto get_env() const noexcept { return stdexec::env<>{}; }
};

TEST(StaticCoro, ReturnSenderDownstreamDestroysOperation)
{
    int value = 0;
    delete_control control;
    auto sndr = static_coro::make_sender<return_sender_value_work,
                                         int_signatures>();
    using op_t = decltype(stdexec::connect(
        std::move(sndr), self_deleting_receiver{&value, &control}));
    auto *op = new op_t(stdexec::connect(
        std::move(sndr), self_deleting_receiver{&value, &control}));
    control.op = op;
    control.destroy = +[](void *p) noexcept {
        delete static_cast<op_t *>(p);
    };

    stdexec::start(*op);
    EXPECT_EQ(value, 42);
}

struct noexcept_return_sender_exception_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_RETURN_SENDER(stdexec::just_error(
            std::make_exception_ptr(std::runtime_error("noexcept"))));
        STATIC_CORO_END
    }
};

#if GTEST_HAS_DEATH_TEST
void start_noexcept_exception_ptr_functor()
{
    auto sndr =
        static_coro::make_sender<noexcept_fail_work, int_signatures>();
    auto op = stdexec::connect(std::move(sndr), value_only_receiver{});
    stdexec::start(op);
}

void start_noexcept_return_sender_exception_ptr()
{
    auto sndr = static_coro::make_sender<
        noexcept_return_sender_exception_work, int_signatures>();
    auto op = stdexec::connect(std::move(sndr), value_only_receiver{});
    stdexec::start(op);
}

void start_noexcept_exception_ptr_lambda()
{
    auto sndr = static_coro::make_sender_with_context<
        std::tuple<>,
        int_signatures>(
        [](auto &ctx) constexpr noexcept
        {
            STATIC_CORO_BEGIN(ctx)
            STATIC_CORO_AWAIT(stdexec::just_error(
                std::make_exception_ptr(std::runtime_error("noexcept lambda"))));
            STATIC_CORO_RETURN_VALUE(0)
            STATIC_CORO_END
        });
    auto op = stdexec::connect(std::move(sndr), value_only_receiver{});
    stdexec::start(op);
}

TEST(StaticCoroDeathTest, NoexceptResumeAwaitedExceptionPtrTerminates)
{
    EXPECT_DEATH(start_noexcept_exception_ptr_functor(), "");
}

TEST(StaticCoroDeathTest, NoexceptContextLambdaAwaitedExceptionPtrTerminates)
{
    EXPECT_DEATH(start_noexcept_exception_ptr_lambda(), "");
}

TEST(StaticCoroDeathTest, NoexceptReturnSenderExceptionPtrTerminates)
{
    EXPECT_DEATH(start_noexcept_return_sender_exception_ptr(), "");
}
#endif

} // namespace
