#pragma once

#include <stdexec/execution.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>
#include <variant>

#if defined(_MSC_VER)
// MSVC bug: constexpr evaluator ignores case labels nested inside another case
#ifndef STATIC_CORO_USE_INPLACE_STORAGE
#define STATIC_CORO_USE_INPLACE_STORAGE 0
#else
#if STATIC_CORO_USE_INPLACE_STORAGE
#error "MSVC bug: constexpr evaluator ignores case labels nested inside another case"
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

namespace static_coro
{

namespace detail
{

struct op_info
{
    std::size_t size = 0;
    std::size_t align = 0;
    std::size_t line = 0;
};

template <class... Ts>
consteval std::size_t max_size()
{
    std::size_t n = 0;
    ([&]()
     {
        if (sizeof(Ts) > n)
            n = sizeof(Ts); }(), ...);
    return n;
}

template <class... Ts>
consteval std::size_t max_align()
{
    std::size_t n = 0;
    ([&]()
     {
        if (alignof(Ts) > n)
            n = alignof(Ts); }(), ...);
    return n;
}

template <class... Es>
struct error_trait;

template <class T>
    requires(!requires(T t) {
        t.index();
    })
struct error_trait<T>
{
    static constexpr std::size_t size = 0;
    static constexpr std::size_t align = 0;
    static constexpr bool has_error = false;
};

template <class... Es>
struct error_trait<std::variant<Es...>>
{
    static_assert(sizeof...(Es) > 0);
    static constexpr std::size_t size = max_size<Es...>();
    static constexpr std::size_t align = max_align<Es...>();
    static constexpr bool has_error = sizeof...(Es) > 0;
};

struct error_handler_t
{
    void (*dispatch_error)(void *storage, void *receiver) noexcept = nullptr;
};

struct drive_state
{
    enum state : char
    {
        pending,
        finished,
        stopped,
        failed
    };

    template <class R, class E>
    void emplace_error(E &&err)
    {
        using err_t = std::decay_t<E>;
        static_assert(sizeof(err_t) <= STATIC_CORO_MAX_ERROR_SIZE);
        new (error) err_t(std::forward<E>(err));
        static constexpr detail::error_handler_t h{
            .dispatch_error = +[](void *storage, void *r) noexcept
                              {
                                  err_t *e = static_cast<err_t *>(storage);
                                  err_t tmp(std::move(*e));
                                  std::destroy_at(e);
                                  auto &rr = *static_cast<R *>(r);
                                  stdexec::set_error(std::move(rr), std::move(tmp));
                              }};
        error_handler = &h;
    }

    void dispatch_error(auto &r) noexcept
    {
        error_handler->dispatch_error(error, std::addressof(r));
    }

    state s = pending;
    alignas(std::max_align_t) std::uint8_t error[STATIC_CORO_MAX_ERROR_SIZE];
    const error_handler_t *error_handler = nullptr;
};

template <class Op>
struct resume_receiver
{
    using receiver_concept = stdexec::receiver_tag;

    constexpr void set_value(auto &&...) noexcept { self->__complete(); }

    constexpr void set_stopped() noexcept
    {
        self->__stop();
    }

    template <class E>
    constexpr void set_error(E &&e) noexcept
    {
        self->__error(std::forward<E>(e));
    }

    constexpr auto get_env() const noexcept
    {
        return stdexec::get_env(self->get_receiver());
    }

    Op *self;
};

template <class Op, bool Inplace>
struct op_with_storage;

template <class Op>
struct op_with_storage<Op, true>
{
    using operation_state_concept = stdexec::operation_state_tag;

    static consteval std::pair<std::size_t, std::size_t> __get_op_info()
    {
        Op op;
        return op.__probe_storage_size();
    }

    static constexpr auto _op_info = __get_op_info();

    // The in-place tag keeps this constructor from being selected when
    // stdexec emplaces a composed operation state through __emplace_from; the
    // conversion to op_with_storage then uses copy elision instead.
    template <class... Args>
    constexpr op_with_storage(std::in_place_t, Args &&...args)
        : op(std::forward<Args>(args)...)
    {
        op.__set_storage(buf);
    }

    constexpr void start() & noexcept
    {
        stdexec::start(op);
    }

    Op op;
    alignas(_op_info.second) std::uint8_t buf[_op_info.first];
};

template <class Op>
struct op_with_storage<Op, false>
{
    using operation_state_concept = stdexec::operation_state_tag;

    // Tagged for the same reason as the in-place-storage specialization above.
    template <class... Args>
    constexpr op_with_storage(std::in_place_t, Args &&...args)
        : op(std::forward<Args>(args)...)
    {
        auto [op_size, _] = op.__probe_storage_size();
        this->total = op_size;
    }

    constexpr ~op_with_storage()
    {
        auto *p = op.__get_storage();
        if (!p)
            return;
        if constexpr (requires { stdexec::get_allocator(stdexec::get_env(op.get_receiver())); })
        {
            auto alloc = stdexec::get_allocator(stdexec::get_env(op.get_receiver()));
            using alloc_t = typename std::allocator_traits<decltype(alloc)>::template rebind_traits<std::uint8_t>;
            alloc_t a{alloc};
            alloc_t::deallocate(a, p, this->total);
        }
        else
        {
            delete[] static_cast<std::uint8_t *>(p);
        }
    }

    constexpr void start() & noexcept
    {
        STDEXEC_TRY
        {
            if constexpr (requires { stdexec::get_allocator(stdexec::get_env(op.get_receiver())); })
            {
                auto alloc = stdexec::get_allocator(stdexec::get_env(op.get_receiver()));
                using alloc_t = typename std::allocator_traits<decltype(alloc)>::template rebind_traits<std::uint8_t>;
                alloc_t a{alloc};
                auto *p = alloc_t::allocate(a, this->total);
                op.__set_storage(p);
            }
            else
            {
                auto *p = new std::uint8_t[this->total];
                op.__set_storage(p);
            }
        }
        STDEXEC_CATCH_ALL
        {
            stdexec::set_error(std::move(op.get_receiver()), std::current_exception());
            return;
        }
        stdexec::start(op);
    }

    Op op;
    std::size_t total = 0;
};

template <class R>
concept receiver_ref = std::is_lvalue_reference_v<R> &&
                       !std::is_const_v<std::remove_reference_t<R>> &&
                       stdexec::receiver<std::remove_reference_t<R>>;

template <class Op, class... Args>
constexpr auto make_op(Args &&...args)
{
    static_assert(requires(Op op) {
        { op.get_receiver() }-> receiver_ref; }, "Operation state should have get_receiver() member function.");
#if STATIC_CORO_USE_INPLACE_STORAGE
    static_assert(std::is_default_constructible_v<Op>, "Operation state should be default constructible.");
    return op_with_storage<Op, true>(std::in_place, std::forward<Args>(args)...);
#else
    return op_with_storage<Op, false>(std::in_place, std::forward<Args>(args)...);
#endif
}

} // namespace detail

} // namespace static_coro
