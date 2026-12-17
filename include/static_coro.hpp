#pragma once

#include <static_coro_detail.hpp>

/**
 * @brief Sequential, coroutine-style authoring of senders without
 * heap-allocated coroutine frames.
 *
 * The @c static_coro facility lets you write asynchronous logic in a
 * sequential style using the pseudo-keywords @c STATIC_CORO_BEGIN,
 * @c STATIC_CORO_AWAIT, and @c STATIC_CORO_END, while keeping the
 * operation state statically sized and free of heap allocation. It is
 * designed for integrating with stdexec-style senders and receivers.
 *
 * @par Overview
 *
 * A "static coroutine" is a member "function-like" block embedded in an
 * operation state class. Unlike a native C++20 coroutine, its frame is
 * probed and sized at compile time and stored directly inside the
 * operation state object. There is no @c coroutine_handle, no promise
 * type, and no dynamic allocation.
 *
 * Because the frame is static:
 *
 * @li The coroutine body may not declare local variables. All state that
 * must survive suspension points must be declared as member variables of
 * the operation state.
 * @li A default constructor must be provided; it is used only
 * at compile time to probe the size of the coroutine frame.
 * @li Members that cannot be default constructed (e.g. a stored receiver)
 * should be wrapped in @c std::optional.
 *
 * @par Example
 *
 * @code
 * struct coro_sender {
 *   using sender_concept = stdexec::sender_tag;
 *   using completion_signatures =
 *       stdexec::completion_signatures<stdexec::set_value_t(std::uint64_t)>;
 *
 *   // The operation state must derive (CRTP) from
 *   // static_coro::operation_state_base.
 *   template <class R>
 *   struct coro_op : static_coro::operation_state_base<coro_op<R>> {
 *     std::optional<R> r;  // Wrapped in std::optional to make it
 *                          // default-constructible.
 *     int i = 0;
 *     std::uint64_t sum = 0;
 *
 *     // The coroutine begins with STATIC_CORO_BEGIN and ends with
 *     // STATIC_CORO_END. It is essentially a member function of coro_op
 *     // and cannot contain local variables.
 *     STATIC_CORO_BEGIN
 *
 *     for (; i < 10; ++i) {
 *       // STATIC_CORO_AWAIT suspends the current coroutine until the
 *       // sender finishes. When the sender completes with set_value, all
 *       // values are ignored and the coroutine resumes. set_error or
 *       // set_stopped will terminate the current coroutine and forward
 *       // the stop/error signal to the receiver obtained from
 *       // 'get_receiver'. If any senders in this coroutine send stop or
 *       // error signals, they must also be declared in
 *       // completion_signatures.
 *       STATIC_CORO_AWAIT(stdexec::just(i + 1) |
 *                         stdexec::then([this](int x) noexcept { sum += x; }));
 *     }
 *
 *     // Call set_* manually; after that, *this may be destroyed.
 *     stdexec::set_value(std::move(*r), sum);
 *     return;
 *
 *     STATIC_CORO_END
 *
 *     // A default constructor is needed to probe the size of the
 *     // coroutine frame; it is called only at compile time. Members that
 *     // cannot be default-constructed can be wrapped in std::optional.
 *     coro_op() = default;
 *
 *     template <class _R>
 *     coro_op(_R &&rr) : r(std::in_place, std::forward<_R>(rr)) {}
 *
 *     // Must have a non-const, noexcept get_receiver member function,
 *     // and it must return a reference to the receiver.
 *     auto &get_receiver() noexcept { return *r; }
 *   };
 *
 *   template <class R>
 *   auto connect(R &&r) && {
 *     // The operation state must be constructed via static_coro::make_op.
 *     return static_coro::make_op<coro_op<std::decay_t<R>>>(
 *         std::forward<R>(r));
 *   }
 * };
 *
 * static_assert(stdexec::sender<coro_sender>);
 * @endcode
 *
 * @par Requirements on the operation state
 *
 * An operation state used with @c static_coro must satisfy all of the
 * following:
 *
 * @li It derives from @c static_coro::operation_state_base&lt;itself&gt;
 * using CRTP.
 * @li It provides a default constructor, used solely to probe
 * the frame size at compile time.
 * @li It provides a non-const, @c noexcept member function @c get_receiver()
 * that returns a reference to its receiver.
 * @li All cross-suspension state is stored in member variables; the
 * coroutine body itself contains no locals.
 *
 * @par The logical steps involved in an await
 *
 * The logical steps involved in @c STATIC_CORO_AWAIT are:
 *
 * @li @c STATIC_CORO_AWAIT suspends the current coroutine and starts the
 * given sender.
 * @li When the sender completes with @c set_value, all completion values
 * are ignored and the coroutine resumes at the point immediately following
 * the await.
 * @li When the sender completes with @c set_error or @c set_stopped, the
 * current coroutine is terminated and the error/stop signal is forwarded
 * directly to the receiver.
 * @li Consequently, if any sender awaited in the coroutine may complete
 * with @c set_error or @c set_stopped, those signatures must also appear in
 * the enclosing sender's @c completion_signatures.
 *
 * @par Thread safety
 *
 * static_coro operation states are not thread-safe. A static coroutine
 * must be resumed on the thread that is currently driving it. Its driver
 * state lives on that thread's stack and is not synchronized for
 * cross-thread completion, so an await must not complete on a different
 * thread. In particular, awaiting a scheduler directly is not allowed:
 *
 * @code
 * // bad code, can not resume on other threads
 * STATIC_CORO_AWAIT(stdexec::schedule(thread_pool.get_scheduler()));
 * @endcode
 *
 * To run work on another thread, return to the original scheduler before
 * the await completes:
 *
 * @code
 * // good code
 * STATIC_CORO_AWAIT(stdexec::get_scheduler() |
 *                   stdexec::let_value([](auto sched) {
 *                       return stdexec::starts_on(thread_pool.get_scheduler(), do_work) |
 *                              stdexec::continues_on(sched);
 *                   }));
 * @endcode
 *
 * As with any stdexec operation state, the coroutine must also not be
 * started or resumed concurrently from multiple threads.
 *
 * @par Completion
 *
 * The coroutine does not complete implicitly. The author must call
 * @c set_value, @c set_error, or @c set_stopped on the receiver manually
 * before returning from the coroutine body. After such a call, the
 * operation state (i.e. @c *this) may be destroyed at any time and must
 * not be accessed further.
 *
 * @par Creating the operation state
 *
 * An operation state must be created through
 * @c static_coro::make_op&lt;Op&gt;(args...). Direct construction of the
 * operation state (e.g. @c coro_op{...}) is not supported, since
 * @c make_op performs the frame embedding and initialization. The state
 * is returned from @c connect and owned by the sender machinery:
 *
 * @code
 * template <class R>
 * auto connect(R &&r) && {
 *   return static_coro::make_op<coro_op<std::decay_t<R>>>(std::forward<R>(r));
 * }
 * @endcode
 *
 */

namespace static_coro
{

    template <class Op>
    struct operation_state_base
    {
        using operation_state_concept = stdexec::operation_state_tag;

        // size, align
        constexpr std::pair<std::size_t, std::size_t> __probe_storage_size()
        {
            std::size_t size = 1;
            std::size_t align = 1;
            Op &b = *static_cast<Op *>(this);

            detail::op_info info;
            b.template __resume<true>(&info);

            int lines = info.line;
            for (int line = 0; line <= lines; ++line)
            {
                b.__set_state(line);
                b.template __resume<true>(&info);
                if (info.size > size)
                    size = info.size;
                if (info.align > align)
                    align = info.align;
            }
            b.__set_state(0);
            return {size, align};
        }

        constexpr operation_state_base() = default;
        operation_state_base(const operation_state_base &) = delete;
        operation_state_base &operator=(const operation_state_base &) = delete;
        operation_state_base(operation_state_base &&) = delete;
        operation_state_base &operator=(operation_state_base &&) = delete;

    private:
        constexpr void drive() noexcept
        {
            using detail::drive_state;
            drive_state st{drive_state::pending};
            _st = &st;
            while (true)
            {
                static_cast<Op *>(this)->__resume();
                if (st.s == drive_state::pending)
                    return; // *this may be destroyed
                // *this still alive
                if (st.s != drive_state::finished)
                {
                    static_cast<Op *>(this)->__resume();
                    return;
                }
                st.s = drive_state::pending;
            }
        }

        detail::drive_state *_st = nullptr;
        std::uint8_t *_storage{};
        uint32_t _value : 31 = 0;
        uint32_t _spawning : 1 = 0;

    public:
        constexpr uint32_t __state() const noexcept
        {
            return _value;
        }

        constexpr void __set_state(uint32_t s) noexcept
        {
            _value = s;
        }

        constexpr void __complete() noexcept
        {
            if (_spawning)
            {
                _st->s = detail::drive_state::finished;
                return;
            }
            drive();
        }

        constexpr void __stop() noexcept
        {
            using detail::drive_state;
            if (_spawning)
            {
                _st->s = drive_state::stopped;
                return;
            }
            drive_state st{drive_state::stopped};
            _st = &st;
            static_cast<Op *>(this)->__resume();
        }

        template <class E>
        constexpr void __error(E &&e) noexcept
        {
            using detail::drive_state;
            using r_t = std::decay_t<decltype(static_cast<Op *>(this)->get_receiver())>;
            if (_spawning)
            {
                _st->emplace_error<r_t>(std::forward<E>(e));
                _st->s = drive_state::failed;
                return;
            }
            drive_state st{drive_state::failed};
            st.emplace_error<r_t>(std::forward<E>(e));
            _st = &st;
            static_cast<Op *>(this)->__resume();
        }

        constexpr std::uint8_t *__get_storage() noexcept
        {
            return _storage;
        }

        constexpr void __set_storage(std::uint8_t *storage)
        {
            _storage = storage;
        }

        constexpr void __dispatch_error() noexcept
        {
            _st->dispatch_error(static_cast<Op *>(this)->get_receiver());
        }

        constexpr void start() & noexcept { drive(); }

        constexpr bool __stopped() const noexcept
        {
            return _st->s == detail::drive_state::stopped;
        }

        constexpr bool __failed() const noexcept
        {
            return _st->s == detail::drive_state::failed;
        }

        template <stdexec::sender S>
        constexpr void __spawn(S &&sndr)
        {
            using op_t = stdexec::connect_result_t<std::decay_t<S>, detail::resume_receiver<Op>>;

            _spawning = 1;
            struct guard
            {
                operation_state_base *self;
                constexpr ~guard() { self->_spawning = 0; }
            } g{this};

            auto *op = new (_storage)
                op_t(stdexec::connect(std::forward<S>(sndr), detail::resume_receiver<Op>{static_cast<Op *>(this)}));
            stdexec::start(*op);
        }
    };


    template <class Op, class... Args>
    constexpr auto make_op(Args &&...args)
    {
        return detail::make_op<Op>(std::forward<Args>(args)...);
    }

} // namespace static_coro

#define STATIC_CORO_BEGIN                                                                       \
    template <bool __ProbeOpStateSize = false>                                                  \
    constexpr void __resume(::static_coro::detail::op_info *__OpStorageInfo = nullptr) noexcept \
    {                                                                                           \
        constexpr int __coro_start_line__ = __LINE__;                                           \
        int __coro_resume_point__ = static_cast<int>(this->__state());                          \
        if constexpr (__ProbeOpStateSize)                                                       \
        {                                                                                       \
            if (__OpStorageInfo->line == 0)                                                     \
                __coro_resume_point__ = -1;                                                     \
            else                                                                                \
                __coro_resume_point__ += __LINE__;                                              \
        }                                                                                       \
        switch (__coro_resume_point__)                                                          \
        case 0:                                                                                 \
        {

#define STATIC_CORO_END                                         \
    }                                                           \
    if constexpr (__ProbeOpStateSize)                           \
    {                                                           \
        __OpStorageInfo->line = __LINE__ - __coro_start_line__; \
    }                                                           \
    }

#define STATIC_CORO_THROW(__ERR_)                                    \
    { ::stdexec::set_error(std::move(this->get_receiver()), (__ERR_)); \
    return; }

#define STATIC_CORO_STOP                                     \
    { ::stdexec::set_stopped(std::move(this->get_receiver())); \
    return; }

#define STATIC_CORO_RETURN_VALUE(...)                                   \
    { ::stdexec::set_value(std::move(this->get_receiver()), __VA_ARGS__); \
    return; }

#define STATIC_CORO_RETURN                                 \
    { ::stdexec::set_value(std::move(this->get_receiver())); \
    return; }

#define STATIC_CORO_AWAIT(__S_)                                                                                                        \
    case __LINE__:                                                                                                                     \
    {                                                                                                                                  \
        using __env_t = std::decay_t<decltype(::stdexec::get_env(this->get_receiver()))>;                                              \
        using __sndr_t = std::decay_t<decltype((__S_))>;                                                                               \
        using __op_t = ::stdexec::connect_result_t<__sndr_t, ::static_coro::detail::resume_receiver<std::decay_t<decltype(*this)>>>;   \
        constexpr std::size_t __error_size = ::static_coro::detail::error_trait<stdexec::error_types_of_t<__sndr_t, __env_t>>::size;   \
        constexpr std::size_t __error_align = ::static_coro::detail::error_trait<stdexec::error_types_of_t<__sndr_t, __env_t>>::align; \
        static_assert(__error_size <= STATIC_CORO_MAX_ERROR_SIZE);                                                                     \
        static_assert(__error_align <= alignof(std::max_align_t));                                                                     \
        constexpr bool __sends_error = ::static_coro::detail::error_trait<stdexec::error_types_of_t<__sndr_t, __env_t>>::has_error; \
        constexpr bool __sends_stop = ::stdexec::sends_stopped<__sndr_t, __env_t>;                                                     \
        if constexpr (__ProbeOpStateSize)                                                                                              \
        {                                                                                                                              \
            __OpStorageInfo->size = sizeof(__op_t);                                                                                    \
            __OpStorageInfo->align = alignof(__op_t);                                                                                  \
            return;                                                                                                                    \
        }                                                                                                                              \
        else if (__coro_resume_point__ == __LINE__)                                                                                    \
        {                                                                                                                              \
            std::destroy_at(static_cast<__op_t *>(static_cast<void *>(this->__get_storage())));                                        \
            if constexpr (__sends_stop)                                                                                                \
            {                                                                                                                          \
                if (this->__stopped())                                                                                                 \
                {                                                                                                                      \
                    ::stdexec::set_stopped(std::move(this->get_receiver()));                                                           \
                    return;                                                                                                            \
                }                                                                                                                      \
            }                                                                                                                          \
            else                                                                                                                       \
            {                                                                                                                          \
                if (this->__stopped()) [[unlikely]]                                                                                    \
                    std::terminate();                                                                                                  \
            }                                                                                                                          \
            if constexpr (__sends_error)                                                                                               \
            {                                                                                                                          \
                if (this->__failed())                                                                                                  \
                {                                                                                                                      \
                    this->__dispatch_error();                                                                                          \
                    return;                                                                                                            \
                }                                                                                                                      \
            }                                                                                                                          \
            else                                                                                                                       \
            {                                                                                                                          \
                if (this->__failed()) [[unlikely]]                                                                                     \
                    std::terminate();                                                                                                  \
            }                                                                                                                          \
            __coro_resume_point__ = 0;                                                                                                 \
        }                                                                                                                              \
        else                                                                                                                           \
        {                                                                                                                              \
            this->__spawn((__S_));                                                                                                     \
            this->__set_state(__LINE__);                                                                                               \
            return;                                                                                                                    \
        }                                                                                                                              \
    }
