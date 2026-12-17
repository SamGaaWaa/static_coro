#pragma once

#include <stdexec/execution.hpp>

#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <stop_token>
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

    auto get_env() const noexcept
    {
        return stdexec::prop{stdexec::get_stop_token, token};
    }
};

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
            control->seen_token =
                stdexec::get_stop_token(stdexec::get_env(**holder));
            control->complete_value = [holder]
            {
                stdexec::set_value(std::move(**holder), 42);
            };
            control->complete_error = [holder]
            {
                stdexec::set_error(
                    std::move(**holder),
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

} // namespace static_coro_test
