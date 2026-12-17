#pragma once

#include <static_coro.hpp>

#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <type_traits>
#include <utility>

namespace static_coro_test
{

// Records the completion channel of a receiver.
struct record
{
    enum class kind
    {
        none,
        value,
        error,
        stopped
    };

    kind k = kind::none;
    std::uint64_t value = 0;
    std::exception_ptr error;
};

// Receiver used by the tests. The stop token in its environment is forwarded
// to every sender awaited by the coroutine.
struct recording_receiver
{
    using receiver_concept = stdexec::receiver_tag;

    record *out;
    std::stop_token token;

    void set_value(std::uint64_t v) noexcept
    {
        out->k = record::kind::value;
        out->value = v;
    }

    void set_error(std::exception_ptr e) noexcept
    {
        out->k = record::kind::error;
        out->error = std::move(e);
    }

    void set_stopped() noexcept { out->k = record::kind::stopped; }

    auto get_env() const noexcept { return stdexec::prop{stdexec::get_stop_token, token}; }
};

inline std::string exception_message(std::exception_ptr e)
{
    try
    {
        std::rethrow_exception(e);
    }
    catch (std::exception const &ex)
    {
        return ex.what();
    }
    catch (...)
    {
        return "<unknown>";
    }
}

// A sender whose completion is triggered explicitly by the test, on the same
// thread. This models an asynchronous completion without violating the
// single-thread requirement of static_coro.
struct deferred_control
{
    std::function<void()> complete_value;
    std::function<void()> complete_error;
    std::function<void()> complete_stopped;
    std::stop_token seen_token;
};

struct deferred_sender
{
    using sender_concept = stdexec::sender_tag;
    using completion_signatures = stdexec::completion_signatures<
        stdexec::set_value_t(int),
        stdexec::set_error_t(std::exception_ptr),
        stdexec::set_stopped_t()>;

    deferred_control *control;

    template <class R>
    struct op
    {
        using operation_state_concept = stdexec::operation_state_tag;

        R r;
        deferred_control *control;

        void start() & noexcept
        {
            auto holder = std::make_shared<std::optional<R>>(std::move(r));
            control->seen_token = stdexec::get_stop_token(stdexec::get_env(**holder));
            control->complete_value = [holder]
            {
                stdexec::set_value(std::move(**holder), 42);
            };
            control->complete_error = [holder]
            {
                stdexec::set_error(std::move(**holder),
                                   std::make_exception_ptr(std::runtime_error("deferred")));
            };
            control->complete_stopped = [holder]
            {
                stdexec::set_stopped(std::move(**holder));
            };
        }
    };

    template <class R>
    auto connect(R r) &&
    {
        return op<std::decay_t<R>>{std::move(r), control};
    }
};

// A coroutine that awaits one deferred sender.
struct deferred_coro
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
            STATIC_CORO_AWAIT(deferred_sender{control});
            STATIC_CORO_RETURN_VALUE(7)
        STATIC_CORO_END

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

// A basic coroutine sender used to test composition with sender adaptors.
struct sum_coro
{
    using sender_concept = stdexec::sender_tag;
    using completion_signatures = stdexec::completion_signatures<
        stdexec::set_value_t(std::uint64_t),
        stdexec::set_error_t(std::exception_ptr)>;

    template <class R>
    struct coro_op : static_coro::operation_state_base<coro_op<R>>
    {
        std::optional<R> r;
        int i = 0;
        std::uint64_t sum = 0;

        STATIC_CORO_BEGIN
            for (; i < 10; ++i)
            {
                STATIC_CORO_AWAIT(stdexec::just(i + 1) |
                                  stdexec::then([this](int x) noexcept {
                                      sum += static_cast<std::uint64_t>(x);
                                  }));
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
    stdexec::operation_state auto connect(R &&rr) &&
    {
        return static_coro::make_op<coro_op<std::decay_t<R>>>(std::forward<R>(rr));
    }
};

// A coroutine that awaits the same sender many times. Used to check that the
// frame size is constant (no stack growth) and to benchmark the switch cost.
struct loop_coro
{
    using sender_concept = stdexec::sender_tag;
    using completion_signatures =
        stdexec::completion_signatures<stdexec::set_value_t(std::uint64_t)>;

    std::uint64_t iterations = 0;

    template <class R>
    struct coro_op : static_coro::operation_state_base<coro_op<R>>
    {
        std::optional<R> r;
        std::uint64_t n = 0;
        std::uint64_t i = 0;

        STATIC_CORO_BEGIN
            for (; i < n; ++i)
            {
                STATIC_CORO_AWAIT(stdexec::just());
            }
            STATIC_CORO_RETURN_VALUE(i)
        STATIC_CORO_END

        consteval coro_op() = default;

        coro_op(std::uint64_t count, R rr)
            : r(std::in_place, std::move(rr))
            , n(count)
        {
        }

        auto &get_receiver() noexcept { return *r; }
    };

    template <class R>
    stdexec::operation_state auto connect(R &&rr) &&
    {
        return static_coro::make_op<coro_op<std::decay_t<R>>>(iterations,
                                                              std::forward<R>(rr));
    }
};

} // namespace static_coro_test
