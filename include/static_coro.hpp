// Copyright (c) 2026 SamGaaWaa
// SPDX-License-Identifier: MIT
//
// Self-contained C++20 static coroutine API.
#pragma once
#include <cassert>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <new>
#include <optional>
#include <stdexec/execution.hpp>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>

#if defined(_MSC_VER)
// MSVC bug: constexpr evaluator ignores case labels nested inside another case
#ifndef STATIC_CORO_USE_INPLACE_STORAGE
#define STATIC_CORO_USE_INPLACE_STORAGE 0
#else
#if STATIC_CORO_USE_INPLACE_STORAGE
#error \
    "MSVC bug: constexpr evaluator ignores case labels nested inside another case"
#endif
#endif
#else
#ifndef STATIC_CORO_USE_INPLACE_STORAGE
#define STATIC_CORO_USE_INPLACE_STORAGE 1
#endif
#endif

#ifndef STATIC_CORO_MAX_ERROR_SIZE
#define STATIC_CORO_MAX_ERROR_SIZE 32
#endif

/**
 * @brief A simplified static coroutine API built on C++20 abbreviated function
 * templates.
 *
 * With @c static_coro the user only writes a functor with a
 * @c static constexpr auto resume(auto& ctx) member (or a stateless lambda
 * with a context) and the library turns it into a stdexec sender; no sender or
 * operation-state boilerplate is needed.
 *
 * @code
 * struct work {
 *   int i = 0;
 *   std::uint64_t sum = 0;
 *
 *   static constexpr auto resume(auto& ctx) noexcept {
 *     STATIC_CORO_BEGIN(ctx)
 *     for (; ctx.i < 10; ++ctx.i) {
 *       STATIC_CORO_AWAIT(stdexec::just(ctx.i) |
 *                             stdexec::then([&ctx](int v) noexcept {
 *                               ctx.sum += static_cast<std::uint64_t>(v);
 *                             }));
 *     }
 *     STATIC_CORO_RETURN_VALUE(ctx.sum)
 *     STATIC_CORO_END
 *   }
 * };
 *
 * using sigs = static_coro::completion_signatures<
 *     stdexec::set_value_t(std::uint64_t)>;
 *
 * auto [sum] = stdexec::sync_wait(
 *     static_coro::make_sender<work, sigs>()).value();
 * @endcode
 *
 * @par Requirements
 *
 * @li C++20.
 * @li The functor must be default-constructible. A default constructed
 * instance is used only at compile time to probe the size of the operation
 * states awaited by the coroutine.
 * @li The functor is constructed in place from the arguments passed to
 * @c make_sender. It does not need to be movable or copyable. A default
 * constructor must still be available for probing.
 * @li The functor's state must be usable in a constant expression (for
 * example integers, pointers, or other literal types). This follows from the
 * compile-time probe. Hoisted local variables are not constructed or
 * destroyed during probing, so their initialization expressions are not
 * evaluated at compile time.
 * @li The functor must provide
 * @c static constexpr auto resume(auto& ctx). The deduced return type is used
 * to discover hoisted local variable storage. It may be @c noexcept, or it
 * may throw; see @par Exceptions.
 * @li Pass the operation-state argument to @c STATIC_CORO_BEGIN, for
 * example @c STATIC_CORO_BEGIN(ctx).
 * @li Awaited error types must fit in @c STATIC_CORO_MAX_ERROR_SIZE (32 bytes
 * by default) and be aligned no more than @c alignof(std::max_align_t).
 * @li Ordinary automatic local variables may not survive an await. Add
 * @c (type, name, init...) declarations to @c STATIC_CORO_BEGIN to hoist local
 * variables into the operation state; see @par Local variables.
 * @li Place @c STATIC_CORO_BEGIN at the start of the body, and put each
 * @c STATIC_CORO_AWAIT, @c STATIC_CORO_AWAIT_INTO,
 * @c STATIC_CORO_RETURN_SENDER, and @c STATIC_CORO_END on its own line. The
 * line offset is used as the resume state.
 *
 * @par Completion
 *
 * The sender's @c completion_signatures are supplied by the user as the second
 * template argument of @c make_sender. They are used verbatim, so they must
 * list every value, error, and stopped completion that the coroutine can
 * produce, including those propagated from awaited senders.
 *
 * When @c resume is not @c noexcept, the signatures must also include
 * @c stdexec::set_error_t(std::exception_ptr). When @c resume is @c noexcept,
 * @c set_error_t(std::exception_ptr) is not required.
 *
 * Every runtime control path must end by calling one of
 * @c STATIC_CORO_RETURN_VALUE, @c STATIC_CORO_RETURN, @c STATIC_CORO_THROW,
 * @c STATIC_CORO_STOP, or @c STATIC_CORO_RETURN_SENDER. These macros return an
 * internal placeholder type, so a path that falls through without completing
 * makes @c resume a non-void function with a missing return and triggers the
 * compiler's return-type warning.
 *
 * Error and stop signals are forwarded with their original types. For example:
 *
 * @code
 * using sigs = static_coro::completion_signatures<
 *     stdexec::set_value_t(std::uint64_t),
 *     stdexec::set_error_t(std::error_code),
 *     stdexec::set_stopped_t()>;
 *
 * auto sndr = static_coro::make_sender<work, sigs>();
 * // or, to pass constructor arguments to work:
 * auto sndr2 = static_coro::make_sender<work, sigs>(42);
 * @endcode
 *
 * @par Assigning await results
 *
 * @c STATIC_CORO_AWAIT_INTO(targets, sender) awaits @c sender and assigns its
 * completion values into existing lvalue targets with @c std::tie. A single
 * target does not need parentheses; multiple targets use a parenthesized list:
 *
 * @code
 * STATIC_CORO_BEGIN(ctx, (int, x, 0), (int, y, 0))
 * STATIC_CORO_AWAIT_INTO(ctx.x, stdexec::just(42));
 * STATIC_CORO_AWAIT_INTO((ctx.x, ctx.y), stdexec::just(1, 2));
 * STATIC_CORO_RETURN_VALUE(ctx.x + ctx.y)
 * STATIC_CORO_END
 * @endcode
 *
 * The targets must outlive the await, so use hoisted locals or functor/context
 * state. The number of targets must match the number of values sent by the
 * sender, and each target must be assignable from the corresponding value.
 *
 * @par Returning a sender
 *
 * @c STATIC_CORO_RETURN_SENDER(sender) ends the coroutine by connecting the
 * sender directly to the downstream receiver and starting it. Value, error,
 * and stopped completions, as well as the receiver environment, are forwarded
 * directly; the sender's completion signatures must be included in the
 * coroutine's declared @c completion_signatures.
 *
 * @code
 * struct forward_work {
 *   static constexpr auto resume(auto& ctx) noexcept {
 *     STATIC_CORO_BEGIN(ctx)
 *     STATIC_CORO_RETURN_SENDER(stdexec::just(42));
 *     STATIC_CORO_END
 *   }
 * };
 * @endcode
 *
 * The returned sender's operation state is stored in the coroutine's frame
 * buffer and is cleaned up when it completes. Put each
 * @c STATIC_CORO_RETURN_SENDER on its own line. Returned sender errors are
 * forwarded directly to the receiver, so they are not limited by
 * @c STATIC_CORO_MAX_ERROR_SIZE.
 *
 * @par Exceptions
 *
 * Exception handling is determined by the @c noexcept specification of
 * @c resume:
 *
 * @li If @c resume is declared @c noexcept, the receiver is not required to
 * accept @c set_error(std::exception_ptr). No implicit @c exception_ptr
 * completion is generated. If an awaited or returned sender completes with
 * @c std::exception_ptr, @c std::terminate() is called instead of propagating
 * that error. Non-exception error types are still forwarded normally.
 * @li If @c resume is not declared @c noexcept, the receiver must accept
 * @c set_error(std::exception_ptr); otherwise compilation fails. Exceptions
 * thrown by @c resume are caught and forwarded using
 * @c stdexec::set_error with @c std::current_exception(). Add
 * @c stdexec::set_error_t(std::exception_ptr) to the sender's completion
 * signatures. A returned sender completing with @c std::exception_ptr
 * forwards that error directly to the receiver.
 *
 * @code
 * struct maybe_throw {
 *   bool fail = false;
 *
 *   static constexpr auto resume(auto& ctx) {
 *     STATIC_CORO_BEGIN(ctx)
 *     if (ctx.fail)
 *       throw std::runtime_error("boom");
 *     STATIC_CORO_RETURN_VALUE(42)
 *     STATIC_CORO_END
 *   }
 * };
 *
 * using sigs = static_coro::completion_signatures<
 *     stdexec::set_value_t(int),
 *     stdexec::set_error_t(std::exception_ptr)>;
 *
 * auto sndr = static_coro::make_sender<maybe_throw, sigs>();
 * @endcode
 *
 * @par Context lambdas
 *
 * A stateless lambda can be used without a context by passing only the
 * completion signatures to @c make_sender_with_context:
 *
 * @code
 * using sigs = static_coro::completion_signatures<
 *     stdexec::set_value_t(std::uint64_t)>;
 *
 * auto sndr = static_coro::make_sender_with_context<sigs>(
 *     [](auto& ctx) constexpr noexcept {
 *       STATIC_CORO_BEGIN(ctx)
 *       STATIC_CORO_RETURN_VALUE(std::uint64_t{42})
 *       STATIC_CORO_END
 *     });
 * @endcode
 *
 * To provide a context, pass the context type before the completion
 * signatures. The context is constructed in place from the arguments
 * following the lambda:
 *
 * @code
 * auto sndr = static_coro::make_sender_with_context<
 *     std::tuple<int, int, std::uint64_t>, sigs>(
 *     [](auto& ctx) constexpr noexcept {
 *       auto& [i, max, sum] = ctx.context();
 *       STATIC_CORO_BEGIN(ctx)
 *       for (; i < max; ++i) {
 *         STATIC_CORO_AWAIT(stdexec::just(i + 1) |
 *                              stdexec::then([&](int v) noexcept {
 *                                sum += static_cast<std::uint64_t>(v);
 *                              }));
 *       }
 *       STATIC_CORO_RETURN_VALUE(sum)
 *       STATIC_CORO_END
 *     },
 *     0, 10, 0);
 * @endcode
 *
 * The lambda must be stateless (default-initializable); the context type must
 * be default-initializable for probing and constructible from the extra
 * arguments. The context itself does not need to be movable or copyable.
 * @c context_wrapper::resume and @c stateless_context_wrapper::resume are
 * conditionally @c noexcept based on the lambda invocation; the same
 * @c noexcept rules described in @par Exceptions apply.
 *
 * @par Local variables
 *
 * Automatic locals cannot survive an await. To keep a local variable across
 * awaits, add a @c (type, name, init...) declaration to the extra arguments
 * passed to @c STATIC_CORO_BEGIN. The library discovers all declared locals by
 * fusing holder types into the operation-state context before probing, so
 * they are stored inline in the operation state and accessed as
 * @c ctx.name:
 *
 * @code
 * struct locals_work {
 *   int max = 100;
 *
 *   constexpr locals_work() = default;
 *   constexpr explicit locals_work(int m) : max(m) {}
 *
 *   static constexpr auto resume(auto& ctx) noexcept {
 *     STATIC_CORO_BEGIN(ctx,
 *         (int, i, ctx.max / 2),
 *         (std::uint64_t, sum, 0))
 *     for (; ctx.i < ctx.max; ++ctx.i) {
 *       STATIC_CORO_AWAIT(stdexec::just(ctx.i) |
 *                             stdexec::then([&ctx](int v) noexcept {
 *                               ctx.sum += static_cast<std::uint64_t>(v);
 *                             }));
 *     }
 *     STATIC_CORO_RETURN_VALUE(ctx.sum)
 *     STATIC_CORO_END
 *   }
 * };
 * @endcode
 *
 * Declarations are comma-separated parenthesized tuples
 * @c (type,\ name,\ init...), up to 16 locals per coroutine. Each local is
 * direct-initialized from the trailing constructor arguments and initialized
 * in declaration order; it may reference the functor/context state and
 * previously declared locals through @c ctx, and is destroyed in reverse order
 * when the operation state is destroyed. Locals are initialized when the
 * operation state is constructed (before @c start). During the compile-time
 * probe a placeholder union member is activated instead, so local
 * initialization is skipped. Wrap @c type in extra parentheses if it contains
 * a comma, for example @c ((std::pair<int,\ int>),\ p,\ 1,\ 2).
 *
 * @par Thread safety
 *
 * An operation state must only be driven by one thread at a time, and an
 * await must not complete on a different thread.
 */
namespace static_coro {

/**
 * @brief Convenience alias for the completion signatures accepted by
 * @c make_sender.
 */
template <class... Sigs>
using completion_signatures = stdexec::completion_signatures<Sigs...>;

namespace detail {

// Storage kind of an operation state:
// - none: probe state, no buffer
// - inplace: buffer is a member of the operation state
// - heap: fallback path with a heap-allocated buffer
enum class storage { none, inplace, heap };

} // namespace detail

template <class Functor, class R, detail::storage K>
struct operation;

namespace detail {

struct op_info {
  std::size_t size = 0;
  std::size_t align = 0;
  std::size_t line = 0;
};

template <class... Ts>
consteval std::size_t max_size() {
  std::size_t n = 0;
  (
      [&]() {
        if (sizeof(Ts) > n)
          n = sizeof(Ts);
      }(),
      ...);
  return n;
}

template <class... Ts>
consteval std::size_t max_align() {
  std::size_t n = 0;
  (
      [&]() {
        if (alignof(Ts) > n)
          n = alignof(Ts);
      }(),
      ...);
  return n;
}

template <class... Es>
struct error_trait;

template <class T>
  requires(!requires(T t) { t.index(); })
struct error_trait<T> {
  static constexpr std::size_t size = 0;
  static constexpr std::size_t align = 0;
  static constexpr bool has_error = false;
};

template <class... Es>
struct error_trait<std::variant<Es...>> {
  static_assert(sizeof...(Es) > 0);
  static constexpr std::size_t size = max_size<Es...>();
  static constexpr std::size_t align = max_align<Es...>();
  static constexpr bool has_error = sizeof...(Es) > 0;
};

struct error_handler_t {
  void (*dispatch_error)(void* storage, void* receiver) noexcept = nullptr;
};

struct drive_state {
  enum state : char { pending, finished, stopped, failed };

  template <class R, class E>
  void emplace_error(E&& err) {
    using err_t = std::decay_t<E>;
    static_assert(sizeof(err_t) <= STATIC_CORO_MAX_ERROR_SIZE);
    static_assert(alignof(err_t) <= alignof(std::max_align_t));
    new (error) err_t(std::forward<E>(err));
    static constexpr detail::error_handler_t h{
        .dispatch_error = +[](void* storage, void* r) noexcept {
          err_t* e = static_cast<err_t*>(storage);
          err_t tmp(std::move(*e));
          std::destroy_at(e);
          auto& rr = *static_cast<R*>(r);
          stdexec::set_error(std::move(rr), std::move(tmp));
        }};
    error_handler = &h;
  }

  void dispatch_error(auto& r) noexcept {
    error_handler->dispatch_error(error, std::addressof(r));
  }

  state s = pending;
  alignas(std::max_align_t) std::uint8_t error[STATIC_CORO_MAX_ERROR_SIZE];
  const error_handler_t* error_handler = nullptr;
};

template <class Op>
struct resume_receiver {
  using receiver_concept = stdexec::receiver_tag;

  Op* self;

  constexpr void set_value(auto&&...) noexcept { self->__complete(); }

  constexpr void set_stopped() noexcept { self->__stop(); }

  template <class E>
  constexpr void set_error(E&& e) noexcept {
    if constexpr (std::same_as<std::decay_t<E>, std::exception_ptr>) {
        if constexpr (Op::__resume_throws())
            self->__error(std::forward<E>(e));
        else
            std::terminate();
    } else
        self->__error(std::forward<E>(e));
  }

  constexpr auto get_env() const noexcept {
    return stdexec::get_env(self->__get_receiver());
  }
};

template <class Sender, class ParentOp>
struct return_sender_op;

template <class Sender, class ParentOp>
struct return_sender_receiver {
  using receiver_concept = stdexec::receiver_tag;
  using self_t = return_sender_op<Sender, ParentOp>;

  ParentOp* parent;

  constexpr self_t* self() const noexcept {
    return static_cast<self_t*>(
        static_cast<void*>(parent->__get_storage()));
  }

  template <class... Args>
  constexpr void set_value(Args&&... args) noexcept {
    auto* p = parent;
    auto* s = self();
    auto values =
        std::tuple<std::decay_t<Args>...>(std::forward<Args>(args)...);
    std::destroy_at(s);
    std::apply(
        [p](auto&&... vals) noexcept {
          stdexec::set_value(std::move(p->__get_receiver()),
                             std::forward<decltype(vals)>(vals)...);
        },
        std::move(values));
  }

  template <class E>
  constexpr void set_error(E&& e) noexcept {
    if constexpr (std::same_as<std::decay_t<E>, std::exception_ptr>) {
      if constexpr (!ParentOp::__resume_throws()) {
        std::terminate();
      } else {
        auto* p = parent;
        auto* s = self();
        std::decay_t<E> err(std::forward<E>(e));
        std::destroy_at(s);
        stdexec::set_error(std::move(p->__get_receiver()), std::move(err));
      }
    } else {
      auto* p = parent;
      auto* s = self();
      std::decay_t<E> err(std::forward<E>(e));
      std::destroy_at(s);
      stdexec::set_error(std::move(p->__get_receiver()), std::move(err));
    }
  }

  constexpr void set_stopped() noexcept {
    auto* p = parent;
    auto* s = self();
    std::destroy_at(s);
    stdexec::set_stopped(std::move(p->__get_receiver()));
  }

  constexpr auto get_env() const noexcept {
    return stdexec::get_env(parent->__get_receiver());
  }
};

template <class Sender, class ParentOp>
struct return_sender_op {
  using operation_state_concept = stdexec::operation_state_tag;
  using receiver_t = return_sender_receiver<Sender, ParentOp>;
  using child_t = stdexec::connect_result_t<Sender, receiver_t>;

  child_t child;

  template <class S>
  constexpr return_sender_op(ParentOp* p, S&& s)
      : child(stdexec::connect(std::forward<S>(s), receiver_t{p})) {}

  return_sender_op(const return_sender_op&) = delete;
  return_sender_op(return_sender_op&&) = delete;
  return_sender_op& operator=(const return_sender_op&) = delete;
  return_sender_op& operator=(return_sender_op&&) = delete;

  void start() & noexcept { stdexec::start(child); }
};

template <class... Targets>
struct await_into_fn {
  std::tuple<Targets&...> targets;

  template <class... Values>
    requires(sizeof...(Values) == sizeof...(Targets))
  constexpr void operator()(Values&&... values) noexcept(
      noexcept(assign(
          std::declval<std::tuple<Targets&...>&>(),
          std::index_sequence_for<Targets...>{},
          std::declval<Values>()...))) {
    assign(targets, std::index_sequence_for<Targets...>{},
           std::forward<Values>(values)...);
  }

 private:
  template <std::size_t... Is, class... Values>
  static constexpr void assign(std::tuple<Targets&...>& t,
                               std::index_sequence<Is...>,
                               Values&&... values) noexcept(
      noexcept(((std::get<Is>(t) = std::forward<Values>(values)), ...))) {
    (((std::get<Is>(t) = std::forward<Values>(values)), ...));
  }
};

template <class... Targets>
constexpr await_into_fn<Targets...> make_await_into(
    std::tuple<Targets&...> targets) noexcept {
  return await_into_fn<Targets...>{std::move(targets)};
}

template <bool Probe>
struct probe_support;

template <>
struct probe_support<true> {
  static constexpr bool __probe_op_state_size() noexcept { return true; }

  constexpr void __set_probe_info(
      ::static_coro::detail::op_info* info) noexcept {
    _info = info;
  }

  constexpr ::static_coro::detail::op_info* __op_storage_info()
      const noexcept {
    return _info;
  }

 private:
  ::static_coro::detail::op_info* _info = nullptr;
};

template <>
struct probe_support<false> {
  static constexpr bool __probe_op_state_size() noexcept { return false; }

  constexpr void __set_probe_info(
      ::static_coro::detail::op_info* info) noexcept {}

  constexpr ::static_coro::detail::op_info* __op_storage_info()
      const noexcept {
    return nullptr;
  }
};

// Three-state storage holder inherited by operation:
// - none: no buffer (compile-time probe)
// - inplace: buffer is a member of the operation state (no pointer)
// - heap: fallback path with a heap-allocated buffer
template <storage K, class F, class R>
struct buf_holder;

template <class F, class R>
struct buf_holder<storage::none, F, R> {};

template <class F, class R>
struct buf_holder<storage::inplace, F, R> {
  static constexpr auto info =
      operation<F, R, storage::none>::__probe_storage_size();
  alignas(info.second) std::uint8_t buf[info.first];

  constexpr std::uint8_t* __get_storage() noexcept { return buf; }
};

template <class F, class R>
struct buf_holder<storage::heap, F, R> {
  std::uint8_t* buf = nullptr;
  std::size_t total = 0;

  constexpr std::uint8_t* __get_storage() noexcept { return buf; }

  // MSVC has a bug with compile-time switch evaluation, so the heap fallback
  // probes the frame size at runtime instead of using a static constexpr
  // member.
  void __init_storage_size() noexcept {
    total = operation<F, R, storage::none>::__probe_storage_size().first;
  }

  constexpr bool __allocate(R& receiver) noexcept {
    STDEXEC_TRY {
      if constexpr (requires {
                      stdexec::get_allocator(stdexec::get_env(receiver));
                    }) {
        auto alloc = stdexec::get_allocator(stdexec::get_env(receiver));
        using alloc_t = typename std::allocator_traits<
            decltype(alloc)>::template rebind_traits<std::uint8_t>;
        alloc_t a{alloc};
        buf = alloc_t::allocate(a, total);
      } else {
        buf = new std::uint8_t[total];
      }
    }
    STDEXEC_CATCH_ALL {
      if constexpr (requires {
                      stdexec::set_error(std::move(receiver),
                                         std::current_exception());
                    }) {
        stdexec::set_error(std::move(receiver), std::current_exception());
        return false;
      } else {
        std::terminate();
      }
    }
    return true;
  }

  constexpr void __deallocate(R& receiver) noexcept {
    if (!buf)
      return;
    if constexpr (requires {
                    stdexec::get_allocator(stdexec::get_env(receiver));
                  }) {
      auto alloc = stdexec::get_allocator(stdexec::get_env(receiver));
      using alloc_t = typename std::allocator_traits<
          decltype(alloc)>::template rebind_traits<std::uint8_t>;
      alloc_t a{alloc};
      alloc_t::deallocate(a, buf, total);
    } else {
      delete[] buf;
    }
    buf = nullptr;
  }
};

template <class Derived>
struct operation_state_base {
  using operation_state_concept = stdexec::operation_state_tag;

  void __complete() noexcept {
    if (_spawning) {
      _st->s = drive_state::finished;
      return;
    }
    drive();
  }

  void __stop() noexcept {
    if (_spawning) {
      _st->s = drive_state::stopped;
      return;
    }
    drive_state st{drive_state::stopped};
    _st = &st;
    static_cast<Derived*>(this)->__resume();
  }

  template <class E>
  void __error(E&& e) noexcept {
    using r_t =
        std::decay_t<decltype(static_cast<Derived*>(this)->__get_receiver())>;
    if (_spawning) {
      _st->template emplace_error<r_t>(std::forward<E>(e));
      _st->s = drive_state::failed;
      return;
    }
    drive_state st{drive_state::failed};
    st.template emplace_error<r_t>(std::forward<E>(e));
    _st = &st;
    static_cast<Derived*>(this)->__resume();
  }

  void __dispatch_error() noexcept {
    _st->dispatch_error(static_cast<Derived*>(this)->__get_receiver());
  }

  void start() & noexcept {
    if (!static_cast<Derived*>(this)->__prepare_storage())
      return;
    drive();
  }

  bool __stopped() const noexcept { return _st->s == drive_state::stopped; }

  bool __failed() const noexcept { return _st->s == drive_state::failed; }

  constexpr std::uint32_t __state() const noexcept { return _value; }

  constexpr void __set_state(std::uint32_t s) noexcept { _value = s; }

  template <stdexec::sender S>
  void __spawn(S&& sndr) {
    using op_t =
        stdexec::connect_result_t<std::decay_t<S>, resume_receiver<Derived>>;

    _spawning = 1;
    struct guard {
      operation_state_base* self;
      ~guard() { self->_spawning = 0; }
    } g{this};

    std::uint8_t* storage = static_cast<Derived*>(this)->__get_storage();
    auto* op = new (storage) op_t(stdexec::connect(
          std::forward<S>(sndr),
          resume_receiver<Derived>{static_cast<Derived*>(this)}));
    stdexec::start(*op);
  }

 private:
  void drive() noexcept {
    drive_state st;
    _st = &st;
    while (true) {
      static_cast<Derived*>(this)->__resume();
      if (st.s == drive_state::pending)
        return;
      if (st.s != drive_state::finished) {
        static_cast<Derived*>(this)->__resume();
        return;
      }
      st.s = drive_state::pending;
    }
  }

  drive_state* _st = nullptr;
  std::uint32_t _value : 31 = 0;
  std::uint32_t _spawning : 1 = 0;
};

template <bool Enable>
struct finish_guard {
  constexpr finish_guard() = default;
  constexpr ~finish_guard() {
    if constexpr (Enable) {
      if (!_dismiss) [[unlikely]] {
        if (std::uncaught_exceptions() == 0)
          std::terminate();  // Should call set_* before return
      }
    }
  }
  constexpr void dismiss() noexcept { _dismiss = true; }
  bool _dismiss{false};
};

template <class F, class Context>
  requires(std::default_initializable<F> && std::default_initializable<Context>)
struct context_wrapper {
  constexpr context_wrapper() = default;

  template <class A, class... _Args>
  constexpr context_wrapper(A&& a, _Args&&... args)
      : _ctx(std::forward<A>(a), std::forward<_Args>(args)...) {}

  context_wrapper(const context_wrapper&) = delete;
  context_wrapper(context_wrapper&&) = delete;
  context_wrapper& operator=(const context_wrapper&) = delete;
  context_wrapper& operator=(context_wrapper&&) = delete;

  template <class Self>
  static constexpr decltype(auto) resume(Self& self)
      noexcept(std::is_nothrow_invocable_v<F, Self&>) {
    return F{}(self);
  }

  constexpr auto& context() noexcept { return _ctx; }

  constexpr const auto& context() const noexcept { return _ctx; }

 private:
  Context _ctx;
};

template <class F>
  requires std::default_initializable<F>
struct stateless_context_wrapper {
  constexpr stateless_context_wrapper() = default;

  stateless_context_wrapper(const stateless_context_wrapper&) = delete;
  stateless_context_wrapper(stateless_context_wrapper&&) = delete;
  stateless_context_wrapper& operator=(const stateless_context_wrapper&) =
      delete;
  stateless_context_wrapper& operator=(stateless_context_wrapper&&) = delete;

  template <class Self>
  static constexpr decltype(auto) resume(Self& self)
      noexcept(std::is_nothrow_invocable_v<F, Self&>) {
    return F{}(self);
  }
};

struct finish_var_def {
  constexpr finish_var_def() noexcept = default;

  template <class T>
  constexpr finish_var_def(T&&) noexcept {}

  static constexpr bool is_finish_var_def() noexcept { return true; }
};

struct finish_placeholder {};

template <class Base, class D>
struct fuse_context {
  struct __var : Base, D {
    template <class... Args>
    constexpr __var(Args&&... args)
        : Base(std::forward<Args>(args)...),
          D(static_cast<Base&>(*this)) {}
  };
  using type = __var;
};

template <class Functor, class Ctx>
struct get_fuse_context {
  constexpr auto operator()() const {
    if constexpr (requires { Ctx::is_finish_var_def(); }) {
      return static_cast<Ctx*>(nullptr);
    } else {
      using local_var_t =
          std::decay_t<decltype(*Functor::resume(std::declval<Ctx&>()))>;
      using fused_t = typename fuse_context<Ctx, local_var_t>::type;
      return get_fuse_context<Functor, fused_t>{}();
    }
  }
};

template <class Functor, class Ctx>
using get_fuse_context_t =
    std::decay_t<decltype(*get_fuse_context<Functor, Ctx>{}())>;

template <class Functor, class R, storage K>
struct operation_core
    : Functor,
      buf_holder<K, Functor, R>,
      probe_support<K == storage::none>,
      operation_state_base<operation<Functor, R, K>> {
  constexpr operation_core() = default;

  template <class RR, class... Args>
    requires stdexec::receiver<std::decay_t<RR>> &&
             std::constructible_from<Functor, Args...>
  operation_core(RR&& rr, Args&&... args)
      : Functor(std::forward<Args>(args)...),
        _r(std::in_place, std::forward<RR>(rr)) {
    if constexpr (K == storage::heap) {
      this->__init_storage_size();
    }
  }

  constexpr ~operation_core() {
    if constexpr (K == storage::heap) {
      if (_r)
        this->__deallocate(*_r);
    }
  }

  constexpr bool __prepare_storage() noexcept {
    if constexpr (K == storage::heap) {
      return this->__allocate(*_r);
    } else {
      return true;
    }
  }

  constexpr auto& __get_receiver() noexcept { return *_r; }

 private:
  std::optional<R> _r;
};

}  // namespace detail

/**
 * @brief The operation state generated for a functor and a receiver.
 *
 * The functor is inherited by the operation state, so the reference passed to
 * @c Functor::resume refers to this derived type.
 */
template <class Functor, class R, detail::storage K>
struct operation
    : detail::get_fuse_context_t<
          Functor, detail::operation_core<Functor, R, K>> {
  using base_t = detail::get_fuse_context_t<
      Functor, detail::operation_core<Functor, R, K>>;

  constexpr operation() = default;

  template <class RR, class... Args>
    requires stdexec::receiver<std::decay_t<RR>> &&
             std::constructible_from<Functor, Args...>
  operation(RR&& rr, Args&&... args)
      : base_t(std::forward<RR>(rr), std::forward<Args>(args)...) {}

  static constexpr bool __resume_throws() {
    return !noexcept(Functor::resume(std::declval<operation&>()));
  }

  constexpr void __resume() noexcept {
    if constexpr (!__resume_throws()) {
      Functor::resume(*static_cast<operation*>(this));
    } else {
      STDEXEC_TRY {
        Functor::resume(*static_cast<operation*>(this));
      }
      STDEXEC_CATCH_ALL {
          stdexec::set_error(std::move(this->__get_receiver()),
                             std::current_exception());
      }
    }
  }

  static constexpr std::pair<std::size_t, std::size_t> __probe_storage_size() {
    using probe_op = operation<Functor, R, detail::storage::none>;

    probe_op probe;
    ::static_coro::detail::op_info info;
    probe.__set_probe_info(&info);
    probe.__set_state(0x7FFFFFFF);
    probe.__resume();

    std::size_t size = 1;
    std::size_t align = 1;
    int lines = static_cast<int>(info.line);
    for (int line = 1; line <= lines; ++line) {
      probe.__set_probe_info(&info);
      probe.__set_state(static_cast<std::uint32_t>(line));
      probe.__resume();
      if (info.size > size)
        size = info.size;
      if (info.align > align)
        align = info.align;
    }
    probe.__set_state(0);
    return {size, align};
  }
};

/**
 * @brief Sender generated by @c make_sender.
 */
template <class Functor, class CompletionSignatures, class... Args>
struct basic_sender {
  using sender_concept = stdexec::sender_tag;
  using completion_signatures = CompletionSignatures;

  std::tuple<Args...> args;

  template <class R>
  stdexec::operation_state auto connect(R&& rr) && {
#if STATIC_CORO_USE_INPLACE_STORAGE
    constexpr detail::storage storage_kind = detail::storage::inplace;
#else
    constexpr detail::storage storage_kind = detail::storage::heap;
#endif
    using op_t = operation<Functor, std::decay_t<R>, storage_kind>;
    return std::apply(
        [r = std::forward<R>(rr)]<class... _Args>(_Args&&... args) mutable {
          return op_t(std::move(r), std::forward<_Args>(args)...);
        },
        std::move(args));
  }
};

/**
 * @brief Turns a functor type into a sender with the given completion
 * signatures.
 *
 * @c Functor is constructed in place inside the operation state from the
 * arguments passed to @c make_sender, so it does not need to be movable or
 * copyable. It must still be default-constructible for the compile-time frame
 * probe.
 *
 * The completion signatures are used verbatim. They must include every value,
 * error, and stopped completion the coroutine can produce.
 */
template <class Functor, class CompletionSignatures, class... Args>
  requires std::constructible_from<Functor, Args...>
constexpr auto make_sender(Args&&... args) {
  static_assert(std::is_default_constructible_v<Functor>,
                "static_coro requires a default-constructible functor for "
                "frame probing");
  return basic_sender<Functor, CompletionSignatures, std::decay_t<Args>...>{
      .args{std::forward<Args>(args)...}};
}

/**
 * @brief Creates a sender from a stateless lambda that needs no context.
 *
 * The lambda receives the operation state as its parameter and can use
 * @c STATIC_CORO_BEGIN and its local variable declarations directly. It must
 * be stateless/default-initializable.
 */
template <class CompletionSignatures, class Functor>
constexpr auto make_sender_with_context(Functor&& f) {
  static_assert(std::is_class_v<std::decay_t<Functor>>,
                "make_sender_with_context requires a lambda or function "
                "object type");
  static_assert(std::default_initializable<std::decay_t<Functor>>,
                "make_sender_with_context requires a stateless/default-"
                "initializable lambda");
  (void)f;
  return make_sender<
      detail::stateless_context_wrapper<std::decay_t<Functor>>,
      CompletionSignatures>();
}

/**
 * @brief Creates a sender from a stateless lambda and an in-place context.
 *
 * The lambda receives the operation state as its parameter and accesses the
 * context through @c ctx.context(). The context is constructed in place from
 * @p args. The lambda must be stateless/default-initializable, and the context
 * must be default-initializable for the compile-time probe.
 */
template <class Context,
          class CompletionSignatures,
          class Functor,
          class... Args>
constexpr auto make_sender_with_context(Functor&& f, Args&&... args) {
  static_assert(std::is_class_v<std::decay_t<Functor>>,
                "make_sender_with_context requires a lambda or function "
                "object type");
  static_assert(std::default_initializable<std::decay_t<Functor>>,
                "make_sender_with_context requires a stateless/default-"
                "initializable lambda");
  static_assert(std::default_initializable<Context>,
                "make_sender_with_context requires a default-initializable "
                "context for frame probing");
  (void)f;
  return make_sender<detail::context_wrapper<std::decay_t<Functor>, Context>,
                     CompletionSignatures>(std::forward<Args>(args)...);
}

}  // namespace static_coro

#define STATIC_CORO_DETAIL_CHECK_N(x, n, ...) n
#define STATIC_CORO_DETAIL_CHECK(...) STATIC_CORO_DETAIL_CHECK_N(__VA_ARGS__, 0, )
#define STATIC_CORO_DETAIL_PROBE(x) x, 1,
#define STATIC_CORO_DETAIL_IS_PAREN_PROBE(...) STATIC_CORO_DETAIL_PROBE(~)
#define STATIC_CORO_DETAIL_IS_PAREN(x) \
  STATIC_CORO_DETAIL_CHECK(STATIC_CORO_DETAIL_IS_PAREN_PROBE x)
#define STATIC_CORO_DETAIL_UNPAREN_I(...) __VA_ARGS__
#define STATIC_CORO_DETAIL_UNPAREN_1(x) STATIC_CORO_DETAIL_UNPAREN_I x
#define STATIC_CORO_DETAIL_UNPAREN_0(x) x
#define STATIC_CORO_DETAIL_UNPAREN_SELECT_I(is_paren, x) \
  STATIC_CORO_DETAIL_UNPAREN_##is_paren(x)
#define STATIC_CORO_DETAIL_UNPAREN_SELECT(is_paren, x) \
  STATIC_CORO_DETAIL_UNPAREN_SELECT_I(is_paren, x)
#define STATIC_CORO_UNPAREN(x) \
  STATIC_CORO_DETAIL_UNPAREN_SELECT(STATIC_CORO_DETAIL_IS_PAREN(x), x)

#define STATIC_CORO_DETAIL_VAR_TYPE(decl) STATIC_CORO_DETAIL_VAR_TYPE_I decl
#define STATIC_CORO_DETAIL_VAR_TYPE_I(type, name, ...) type
#define STATIC_CORO_DETAIL_VAR_NAME(decl) STATIC_CORO_DETAIL_VAR_NAME_I decl
#define STATIC_CORO_DETAIL_VAR_NAME_I(type, name, ...) name
#define STATIC_CORO_DETAIL_VAR_INIT(decl) STATIC_CORO_DETAIL_VAR_INIT_I decl
#define STATIC_CORO_DETAIL_VAR_INIT_I(type, name, ...) __VA_ARGS__

#define STATIC_CORO_DETAIL_DEF_VAR(CTX, TYPE, NAME, ...)                   \
  if constexpr (!requires { CTX.NAME; }) {                                 \
    using __ctx_t = std::decay_t<decltype(CTX)>;                           \
    struct __coro_local_var {                                              \
      struct __probe_placeholder {                                         \
        constexpr __probe_placeholder() = default;                         \
      };                                                                   \
      union {                                                              \
        STATIC_CORO_UNPAREN(TYPE) NAME;                                    \
        __probe_placeholder __placeholder;                                 \
      };                                                                   \
      constexpr __coro_local_var(__ctx_t& CTX) : __placeholder{} {         \
        if constexpr (!__ctx_t::__probe_op_state_size()) {                 \
          ::new (std::addressof(NAME))                                     \
              STATIC_CORO_UNPAREN(TYPE)(__VA_ARGS__);                      \
        }                                                                  \
      }                                                                    \
      constexpr ~__coro_local_var() {                                      \
        if constexpr (!__ctx_t::__probe_op_state_size()) {                 \
          std::destroy_at(std::addressof(NAME));                           \
        }                                                                  \
      }                                                                    \
      __coro_local_var(const __coro_local_var&) = delete;                  \
      __coro_local_var(__coro_local_var&&) = delete;                       \
      __coro_local_var& operator=(const __coro_local_var&) = delete;       \
      __coro_local_var& operator=(__coro_local_var&&) = delete;            \
    };                                                                     \
    return static_cast<__coro_local_var*>(nullptr);                        \
  } else

#define STATIC_CORO_DETAIL_DEF_VAR_ITEM_1(CTX, decl)                       \
  STATIC_CORO_DETAIL_DEF_VAR(                                              \
      CTX,                                                                 \
      STATIC_CORO_DETAIL_VAR_TYPE(decl),                                   \
      STATIC_CORO_DETAIL_VAR_NAME(decl),                                   \
      STATIC_CORO_DETAIL_VAR_INIT(decl))

#define STATIC_CORO_DETAIL_DEF_VAR_ITEM_0(CTX, decl)

#define STATIC_CORO_DETAIL_DEF_VAR_ITEM_SELECT_I(is_paren, CTX, decl)      \
  STATIC_CORO_DETAIL_DEF_VAR_ITEM_##is_paren(CTX, decl)
#define STATIC_CORO_DETAIL_DEF_VAR_ITEM_SELECT(is_paren, CTX, decl)        \
  STATIC_CORO_DETAIL_DEF_VAR_ITEM_SELECT_I(is_paren, CTX, decl)
#define STATIC_CORO_DETAIL_DEF_VAR_ITEM(CTX, decl)                         \
  STATIC_CORO_DETAIL_DEF_VAR_ITEM_SELECT(                                  \
      STATIC_CORO_DETAIL_IS_PAREN(decl), CTX, decl)

#define STATIC_CORO_DETAIL_COUNT_I(                                         \
    _1, _2, _3, _4, _5, _6, _7, _8, _9, _10,                              \
    _11, _12, _13, _14, _15, _16, _17, N, ...) N
#define STATIC_CORO_DETAIL_COUNT(...)                                      \
  STATIC_CORO_DETAIL_COUNT_I(                                              \
      __VA_ARGS__, 17, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1)

#define STATIC_CORO_DETAIL_FOR_EACH_1(M, CTX, A) M(CTX, A)
#define STATIC_CORO_DETAIL_FOR_EACH_2(M, CTX, A, ...) \
  M(CTX, A) STATIC_CORO_DETAIL_FOR_EACH_1(M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH_3(M, CTX, A, ...) \
  M(CTX, A) STATIC_CORO_DETAIL_FOR_EACH_2(M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH_4(M, CTX, A, ...) \
  M(CTX, A) STATIC_CORO_DETAIL_FOR_EACH_3(M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH_5(M, CTX, A, ...) \
  M(CTX, A) STATIC_CORO_DETAIL_FOR_EACH_4(M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH_6(M, CTX, A, ...) \
  M(CTX, A) STATIC_CORO_DETAIL_FOR_EACH_5(M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH_7(M, CTX, A, ...) \
  M(CTX, A) STATIC_CORO_DETAIL_FOR_EACH_6(M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH_8(M, CTX, A, ...) \
  M(CTX, A) STATIC_CORO_DETAIL_FOR_EACH_7(M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH_9(M, CTX, A, ...) \
  M(CTX, A) STATIC_CORO_DETAIL_FOR_EACH_8(M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH_10(M, CTX, A, ...) \
  M(CTX, A) STATIC_CORO_DETAIL_FOR_EACH_9(M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH_11(M, CTX, A, ...) \
  M(CTX, A) STATIC_CORO_DETAIL_FOR_EACH_10(M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH_12(M, CTX, A, ...) \
  M(CTX, A) STATIC_CORO_DETAIL_FOR_EACH_11(M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH_13(M, CTX, A, ...) \
  M(CTX, A) STATIC_CORO_DETAIL_FOR_EACH_12(M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH_14(M, CTX, A, ...) \
  M(CTX, A) STATIC_CORO_DETAIL_FOR_EACH_13(M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH_15(M, CTX, A, ...) \
  M(CTX, A) STATIC_CORO_DETAIL_FOR_EACH_14(M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH_16(M, CTX, A, ...) \
  M(CTX, A) STATIC_CORO_DETAIL_FOR_EACH_15(M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH_17(M, CTX, A, ...) \
  M(CTX, A) STATIC_CORO_DETAIL_FOR_EACH_16(M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH_DISPATCH_I(N, M, CTX, ...) \
  STATIC_CORO_DETAIL_FOR_EACH_##N(M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH_DISPATCH(N, M, CTX, ...) \
  STATIC_CORO_DETAIL_FOR_EACH_DISPATCH_I(N, M, CTX, __VA_ARGS__)
#define STATIC_CORO_DETAIL_FOR_EACH(M, CTX, ...) \
  STATIC_CORO_DETAIL_FOR_EACH_DISPATCH( \
      STATIC_CORO_DETAIL_COUNT(__VA_ARGS__), M, CTX, __VA_ARGS__)

#define STATIC_CORO_BEGIN(__Self_, ...)                                    \
  STATIC_CORO_DETAIL_FOR_EACH(                                             \
      STATIC_CORO_DETAIL_DEF_VAR_ITEM, __Self_, __VA_ARGS__,)              \
  if constexpr (!requires { __Self_.is_finish_var_def(); }) {              \
    return static_cast<::static_coro::detail::finish_var_def*>(nullptr);   \
  } else {                                                                 \
    constexpr int __coro_start_line__ = __LINE__;                          \
    auto& __self = (__Self_);                                              \
    using __self_t = std::decay_t<decltype(__self)>;                       \
    using __coro_placeholder_t =                                           \
        ::static_coro::detail::finish_placeholder;                         \
    ::static_coro::detail::finish_guard<!__self_t::__probe_op_state_size()> \
        __coro_guard__;                                                    \
    switch (__self.__state()) {                                            \
    case 0: {

#define STATIC_CORO_END                                                \
  }                                                                    \
    break;                                                             \
  default:                                                             \
    if constexpr (__self_t::__probe_op_state_size()) {                 \
      break;                                                           \
    } else {                                                           \
      return __coro_placeholder_t{};                                   \
    }                                                                  \
  }                                                                    \
  if constexpr (__self_t::__probe_op_state_size()) {                   \
    __self.__op_storage_info()->line = __LINE__ - __coro_start_line__; \
    return __coro_placeholder_t{};                                     \
  }                                                                    \
  }

#define STATIC_CORO_AWAIT(...)                                              \
  case (__LINE__ - __coro_start_line__): {                                     \
    static_assert(__LINE__ - __coro_start_line__ > 0);                         \
    using __sndr_t = std::decay_t<decltype((__VA_ARGS__))>;                    \
    using __env_t =                                                            \
        std::decay_t<decltype(::stdexec::get_env(__self.__get_receiver()))>;   \
    using __op_t = ::stdexec::connect_result_t<                                \
        __sndr_t, ::static_coro::detail::resume_receiver<__self_t>>;           \
    constexpr std::size_t __error_size =                                       \
        ::static_coro::detail::error_trait<                                    \
            ::stdexec::error_types_of_t<__sndr_t, __env_t>>::size;             \
    constexpr std::size_t __error_align =                                      \
        ::static_coro::detail::error_trait<                                    \
            ::stdexec::error_types_of_t<__sndr_t, __env_t>>::align;            \
    static_assert(__error_size <= STATIC_CORO_MAX_ERROR_SIZE);                 \
    static_assert(__error_align <= alignof(std::max_align_t));                 \
    constexpr bool __sends_error =                                             \
        ::static_coro::detail::error_trait<                                    \
            ::stdexec::error_types_of_t<__sndr_t, __env_t>>::has_error;        \
    constexpr bool __sends_stop =                                              \
        ::stdexec::sends_stopped<__sndr_t, __env_t>;                           \
    if constexpr (__self_t::__probe_op_state_size()) {                         \
      __self.__op_storage_info()->size = sizeof(__op_t);                       \
      __self.__op_storage_info()->align = alignof(__op_t);                     \
      return __coro_placeholder_t{};                                           \
    } else if (__self.__state() == (__LINE__ - __coro_start_line__)) {         \
      std::destroy_at(                                                         \
          static_cast<__op_t*>(static_cast<void*>(__self.__get_storage())));   \
      if constexpr (__sends_stop) {                                            \
        if (__self.__stopped()) {                                              \
          __coro_guard__.dismiss();                                            \
          ::stdexec::set_stopped(std::move(__self.__get_receiver()));          \
          return __coro_placeholder_t{};                                       \
        }                                                                      \
      } else {                                                                 \
        if (__self.__stopped()) [[unlikely]]                                   \
          std::terminate();                                                    \
      }                                                                        \
      if constexpr (__sends_error) {                                           \
        if (__self.__failed()) {                                               \
          __coro_guard__.dismiss();                                            \
          __self.__dispatch_error();                                           \
          return __coro_placeholder_t{};                                       \
        }                                                                      \
      } else {                                                                 \
        if (__self.__failed()) [[unlikely]]                                    \
          std::terminate();                                                    \
      }                                                                        \
      __self.__set_state(0);                                                   \
    } else {                                                                   \
      __self.__spawn((__VA_ARGS__));                                           \
      __self.__set_state(__LINE__ - __coro_start_line__);                      \
      __coro_guard__.dismiss();                                                \
      return __coro_placeholder_t{};                                           \
    }                                                                          \
  }

#define STATIC_CORO_AWAIT_INTO(targets, ...)                                \
  STATIC_CORO_AWAIT((__VA_ARGS__) | ::stdexec::then(                        \
      ::static_coro::detail::make_await_into(                               \
          ::std::tie(STATIC_CORO_UNPAREN(targets)))))

#define STATIC_CORO_RETURN_SENDER(...)                                     \
  {                                                                        \
    case (__LINE__ - __coro_start_line__): {                               \
      static_assert(__LINE__ - __coro_start_line__ > 0);                   \
      using __sndr_t = std::decay_t<decltype((__VA_ARGS__))>;              \
      using __op_t = ::static_coro::detail::return_sender_op<              \
          __sndr_t, __self_t>;                                             \
      if constexpr (__self_t::__probe_op_state_size()) {                   \
        __self.__op_storage_info()->size = sizeof(__op_t);                 \
        __self.__op_storage_info()->align = alignof(__op_t);               \
        return __coro_placeholder_t{};                                     \
      } else {                                                             \
        __coro_guard__.dismiss();                                          \
        auto* __op = ::new (static_cast<void*>(__self.__get_storage()))    \
            __op_t(&__self, (__VA_ARGS__));                                \
        ::stdexec::start(*__op);                                           \
        return __coro_placeholder_t{};                                     \
      }                                                                    \
    }                                                                      \
  }

#define STATIC_CORO_RETURN_VALUE(...)                                     \
  {                                                                          \
    __coro_guard__.dismiss();                                                \
    ::stdexec::set_value(std::move(__self.__get_receiver()), (__VA_ARGS__)); \
    return __coro_placeholder_t{};                                           \
  }

#define STATIC_CORO_RETURN                                     \
  {                                                            \
    __coro_guard__.dismiss();                                  \
    ::stdexec::set_value(std::move(__self.__get_receiver())); \
    return __coro_placeholder_t{};                            \
  }

#define STATIC_CORO_THROW(__E_)                                    \
  {                                                                   \
    __coro_guard__.dismiss();                                         \
    ::stdexec::set_error(std::move(__self.__get_receiver()), (__E_)); \
    return __coro_placeholder_t{};                                    \
  }

#define STATIC_CORO_STOP                                     \
  {                                                             \
    __coro_guard__.dismiss();                                   \
    ::stdexec::set_stopped(std::move(__self.__get_receiver())); \
    return __coro_placeholder_t{};                              \
  }

/*
#include <cstdio>

struct my_op {
  int max = 100;
  int i = 0;
  unsigned long sum = 0;

  // call by the library at compile-time
  my_op() = default;

  my_op(int x) : max(x) {}

  static constexpr auto resume(auto& ctx) noexcept {
    STATIC_CORO_BEGIN(ctx)
    for (; ctx.i < ctx.max; ++ctx.i) {
      STATIC_CORO_AWAIT(stdexec::just(ctx.i + 1) |
                           stdexec::then([&](int x) noexcept { ctx.sum += x; }));
    }
    STATIC_CORO_RETURN_VALUE(ctx.sum);
    STATIC_CORO_END
  }
};

struct my_receiver {
  using receiver_concept = stdexec::receiver_tag;

  void set_value(unsigned long x) noexcept { std::printf("%lu\n", x); }

  void set_stopped() noexcept {}

  void set_error(auto e) noexcept {
    std::printf("unhandled exception\n");
  }
};

void test() {
  using sig =
      stdexec::completion_signatures<stdexec::set_value_t(unsigned long)>;
  auto sndr = static_coro::make_sender<my_op, sig>(699);

    // auto sndr = static_coro::make_sender_with_context<sig>(
    //     [](auto& ctx) noexcept {
    //       STATIC_CORO_BEGIN(ctx,
    //         (int, max, 100),
    //         (int, i, 0),
    //         (unsigned long, sum, 0))
    //       for (; ctx.i < ctx.max; ++ctx.i) {
    //         STATIC_CORO_AWAIT(stdexec::just(ctx.i + 1) |
    //                              stdexec::then([&](int x) noexcept { ctx.sum +=
    //                              x; }));
    //       }
    //       STATIC_CORO_RETURN_VALUE(ctx.sum);
    //       STATIC_CORO_END
    //     });

  // auto [sum] = stdexec::sync_wait(std::move(sndr)).value();
  // std::cout << sum << '\n';

  auto op = stdexec::connect(std::move(sndr), my_receiver{});
  std::printf("%zu\n", sizeof(op));
  stdexec::start(op);
}

int main() {
  test();
}
*/
