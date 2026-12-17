#include "test_support.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <exception>
#include <memory>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <type_traits>
#include <utility>

namespace
{

using namespace static_coro_test;

// ---------------------------------------------------------------------------
// Synchronous completion on the three channels
// ---------------------------------------------------------------------------
struct sync_value_coro
{
    using sender_concept = stdexec::sender_tag;
    using completion_signatures =
        stdexec::completion_signatures<stdexec::set_value_t(std::uint64_t)>;

    template <class R>
    struct coro_op : static_coro::operation_state_base<coro_op<R>>
    {
        std::optional<R> r;
        std::uint64_t got = 0;

        STATIC_CORO_BEGIN
            STATIC_CORO_AWAIT(stdexec::just(std::uint64_t{42}) |
                              stdexec::then([this](std::uint64_t v) noexcept { got = v; }));
            STATIC_CORO_RETURN_VALUE(got)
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

struct sync_error_coro
{
    using sender_concept = stdexec::sender_tag;
    using completion_signatures = stdexec::completion_signatures<
        stdexec::set_value_t(std::uint64_t),
        stdexec::set_error_t(std::exception_ptr)>;

    template <class R>
    struct coro_op : static_coro::operation_state_base<coro_op<R>>
    {
        std::optional<R> r;

        STATIC_CORO_BEGIN
            STATIC_CORO_AWAIT(stdexec::just_error(
                std::make_exception_ptr(std::runtime_error("sync"))));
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

struct sync_stopped_coro
{
    using sender_concept = stdexec::sender_tag;
    using completion_signatures = stdexec::completion_signatures<
        stdexec::set_value_t(std::uint64_t),
        stdexec::set_stopped_t()>;

    template <class R>
    struct coro_op : static_coro::operation_state_base<coro_op<R>>
    {
        std::optional<R> r;

        STATIC_CORO_BEGIN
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

// ---------------------------------------------------------------------------
// Mixed synchronous / asynchronous resumption
// ---------------------------------------------------------------------------
struct mixed_coro
{
    using sender_concept = stdexec::sender_tag;
    using completion_signatures = stdexec::completion_signatures<
        stdexec::set_value_t(std::uint64_t),
        stdexec::set_error_t(std::exception_ptr),
        stdexec::set_stopped_t()>;

    std::shared_ptr<deferred_control> control;

    template <class R>
    struct coro_op : static_coro::operation_state_base<coro_op<R>>
    {
        std::optional<R> r;
        deferred_control *control;

        STATIC_CORO_BEGIN
            STATIC_CORO_AWAIT(stdexec::just(1) |
                              stdexec::then([this](int v) noexcept { sum += v; }));
            STATIC_CORO_AWAIT(deferred_sender{control} |
                              stdexec::then([this](int v) noexcept { sum += v; }));
            STATIC_CORO_AWAIT(stdexec::just(3) |
                              stdexec::then([this](int v) noexcept { sum += v; }));
            STATIC_CORO_RETURN_VALUE(sum)
        STATIC_CORO_END

        std::uint64_t sum = 0;

        consteval coro_op() = default;

        coro_op(deferred_control *c, R rr)
            : r(std::in_place, std::move(rr))
            , control(c)
        {
        }

        auto &get_receiver() noexcept { return *r; }
    };

    template <class R>
    stdexec::operation_state auto connect(R &&rr) &&
    {
        return static_coro::make_op<coro_op<std::decay_t<R>>>(control.get(),
                                                              std::forward<R>(rr));
    }
};

// ---------------------------------------------------------------------------
// Stop-token propagation through the receiver environment
// ---------------------------------------------------------------------------
struct stop_token_coro
{
    using sender_concept = stdexec::sender_tag;
    using completion_signatures =
        stdexec::completion_signatures<stdexec::set_value_t(std::uint64_t)>;

    template <class R>
    struct coro_op : static_coro::operation_state_base<coro_op<R>>
    {
        std::optional<R> r;
        bool saw_stop = false;

        STATIC_CORO_BEGIN
            STATIC_CORO_AWAIT(stdexec::read_env(stdexec::get_stop_token) |
                              stdexec::then([this](std::stop_token token) noexcept {
                                  saw_stop = token.stop_requested();
                              }));
            STATIC_CORO_RETURN_VALUE(static_cast<std::uint64_t>(saw_stop))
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

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------
TEST(Runtime, SyncValue)
{
    record out;
    auto op = stdexec::connect(sync_value_coro{}, recording_receiver{&out, {}});
    stdexec::start(op);

    ASSERT_EQ(out.k, record::kind::value);
    EXPECT_EQ(out.value, 42u);
}

TEST(Runtime, SyncError)
{
    record out;
    auto op = stdexec::connect(sync_error_coro{}, recording_receiver{&out, {}});
    stdexec::start(op);

    ASSERT_EQ(out.k, record::kind::error);
    EXPECT_EQ(exception_message(out.error), "sync");
}

TEST(Runtime, SyncStopped)
{
    record out;
    auto op = stdexec::connect(sync_stopped_coro{}, recording_receiver{&out, {}});
    stdexec::start(op);

    EXPECT_EQ(out.k, record::kind::stopped);
}

TEST(Runtime, AsyncValue)
{
    auto control = std::make_shared<deferred_control>();
    record out;
    auto op = stdexec::connect(deferred_coro{control}, recording_receiver{&out, {}});

    stdexec::start(op);
    EXPECT_EQ(out.k, record::kind::none);

    control->complete_value();

    ASSERT_EQ(out.k, record::kind::value);
    EXPECT_EQ(out.value, 7u);
}

TEST(Runtime, AsyncError)
{
    auto control = std::make_shared<deferred_control>();
    record out;
    auto op = stdexec::connect(deferred_coro{control}, recording_receiver{&out, {}});

    stdexec::start(op);
    EXPECT_EQ(out.k, record::kind::none);

    control->complete_error();

    ASSERT_EQ(out.k, record::kind::error);
    EXPECT_EQ(exception_message(out.error), "deferred");
}

TEST(Runtime, AsyncStopped)
{
    auto control = std::make_shared<deferred_control>();
    record out;
    auto op = stdexec::connect(deferred_coro{control}, recording_receiver{&out, {}});

    stdexec::start(op);
    EXPECT_EQ(out.k, record::kind::none);

    control->complete_stopped();

    EXPECT_EQ(out.k, record::kind::stopped);
}

TEST(Runtime, MixedSyncAndAsync)
{
    auto control = std::make_shared<deferred_control>();
    record out;
    auto op = stdexec::connect(mixed_coro{control}, recording_receiver{&out, {}});

    stdexec::start(op);
    EXPECT_EQ(out.k, record::kind::none);

    control->complete_value();

    ASSERT_EQ(out.k, record::kind::value);
    EXPECT_EQ(out.value, 1u + 42u + 3u);
}

TEST(ThreadSafety, StopTokenForwardedToInnerSender)
{
    std::stop_source source;
    source.request_stop();

    record out;
    auto op = stdexec::connect(stop_token_coro{},
                               recording_receiver{&out, source.get_token()});
    stdexec::start(op);

    ASSERT_EQ(out.k, record::kind::value);
    EXPECT_EQ(out.value, 1u);
}

TEST(ThreadSafety, StopTokenSeenByDeferredSender)
{
    std::stop_source source;
    auto control = std::make_shared<deferred_control>();
    record out;
    auto op = stdexec::connect(deferred_coro{control},
                               recording_receiver{&out, source.get_token()});

    stdexec::start(op);
    source.request_stop();

    EXPECT_TRUE(control->seen_token.stop_requested());

    control->complete_stopped();
    EXPECT_EQ(out.k, record::kind::stopped);
}

TEST(Stack, MillionAwaitLoopDoesNotGrowTheStack)
{
    constexpr std::uint64_t iterations = 1'000'000;
    record out;

    auto op = stdexec::connect(loop_coro{iterations}, recording_receiver{&out, {}});
    stdexec::start(op);

    ASSERT_EQ(out.k, record::kind::value);
    EXPECT_EQ(out.value, iterations);
}

} // namespace
