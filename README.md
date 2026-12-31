# static_coro

C++20 static coroutine without heap allocation.

## Requirements

- CMake 3.28 or newer
- A C++20 compiler
- [stdexec](https://github.com/NVIDIA/stdexec) (downloaded automatically by default)

## Usage

`static_coro` is header-only. Include `static_coro.hpp` and link against
`static_coro::static_coro`.

Define a functor with a `static constexpr auto resume(auto& ctx)` member; the
library generates the sender and operation state. The function may be
`noexcept`, or it may throw (see [Exceptions](#exceptions)).

```cpp
#include <static_coro.hpp>

#include <cstdint>
#include <iostream>

using sum_signatures = static_coro::completion_signatures<
    stdexec::set_value_t(std::uint64_t)>;

struct sum_work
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

int main()
{
    auto [sum] = stdexec::sync_wait(
                     static_coro::make_sender<sum_work, sum_signatures>())
                     .value();
    std::cout << sum << '\n'; // 45
}
```

`make_sender` takes the functor type and completion signatures as template
arguments and constructs the functor in place from the function arguments, so
the functor does not need to be movable or copyable:

```cpp
auto sndr = static_coro::make_sender<work, sigs>(constructor_arg1, ...);
```

The completion signatures are used verbatim. They must list every value, error,
and stopped completion the coroutine can produce, including those propagated
from awaited senders. Errors keep their original types, so both error codes and
`std::exception_ptr` work.

### Context lambdas

For a stateless lambda that takes the operation state as a normal parameter
and does not need extra context, pass only the completion signatures:

```cpp
auto sndr = static_coro::make_sender_with_context<sigs>(
    [](auto &ctx) noexcept {
        STATIC_CORO_BEGIN(ctx,
            (int, i, 0),
            (std::uint64_t, sum, 0))
        for (; ctx.i < 10; ++ctx.i) {
            STATIC_CORO_AWAIT(stdexec::just(ctx.i + 1) |
                              stdexec::then([&](int v) noexcept {
                                  ctx.sum += static_cast<std::uint64_t>(v);
                              }));
        }
        STATIC_CORO_RETURN_VALUE(ctx.sum)
        STATIC_CORO_END
    });
```

To provide a context, pass the context type before the completion signatures.
The context holds the coroutine state and is constructed in place from
`ctx_args`:

```cpp
auto sndr = static_coro::make_sender_with_context<
    std::tuple<int, int, std::uint64_t>, sigs>(
    [](auto &ctx) constexpr noexcept {
        auto &[i, max, sum] = ctx.context();
        STATIC_CORO_BEGIN(ctx)
        for (; i < max; ++i) {
            STATIC_CORO_AWAIT(stdexec::just(i + 1) |
                              stdexec::then([&](int v) noexcept {
                                  sum += static_cast<std::uint64_t>(v);
                              }));
        }
        STATIC_CORO_RETURN_VALUE(sum)
        STATIC_CORO_END
    },
    0, 10, 0);
```

The lambda must be stateless/default-initializable; when a context is used it
must be default-initializable for probing and constructible from the extra
arguments.

### Local variables

Ordinary automatic locals cannot survive an await. To keep a local across
awaits, add a `(type, name, init...)` declaration to the extra arguments of
`STATIC_CORO_BEGIN`. The library fuses the local holders into the operation
state context before probing, so the locals are stored inline in the operation
state and accessed through `ctx`:

```cpp
struct locals_work
{
    int max = 0;

    constexpr locals_work() = default;
    constexpr explicit locals_work(int m) : max(m) {}

    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx,
            (int, i, ctx.max / 2),
            (std::uint64_t, sum, 0))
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
```

Declarations are comma-separated parenthesized tuples `(type, name, init...)`,
up to 16 locals per coroutine. Each local is direct-initialized from the
trailing constructor arguments and initialized in declaration order; it may
reference the functor/context state and earlier locals through `ctx`, and is
destroyed in reverse order when the operation state is destroyed. Wrap `type`
in extra parentheses if it contains a comma; for example,
`((std::pair<int, int>), p, 1, 2)`.

Locals are initialized when the operation state is constructed, before
`start`. During the compile-time probe the holder activates a placeholder union
member instead, so local initializers are not evaluated at compile time.

### Assigning await results

`STATIC_CORO_AWAIT_INTO(targets, sender)` awaits `sender` and assigns its
completion values into existing lvalue targets according to `std::tie`. A
single target does not need parentheses; multiple targets use a parenthesized
tuple:

```cpp
STATIC_CORO_BEGIN(ctx, (int, x, 0), (int, y, 0))
STATIC_CORO_AWAIT_INTO(ctx.x, stdexec::just(42));
STATIC_CORO_AWAIT_INTO((ctx.x, ctx.y), stdexec::just(1, 2));
STATIC_CORO_RETURN_VALUE(ctx.x + ctx.y)
STATIC_CORO_END
```

The targets must outlive the await, so use hoisted locals or functor/context
state. The target count must match the sender's value count.
`STATIC_CORO_AWAIT_INTO` must be placed on its own line like
`STATIC_CORO_AWAIT`.

### Returning a sender

Use `STATIC_CORO_RETURN_SENDER(sender)` to end the coroutine by connecting the
sender directly to the downstream receiver and starting it:

```cpp
struct forward_work
{
    static constexpr auto resume(auto &ctx) noexcept
    {
        STATIC_CORO_BEGIN(ctx)
        STATIC_CORO_RETURN_SENDER(stdexec::just(42));
        STATIC_CORO_END
    }
};
```

The returned sender's value, error, and stopped completions are forwarded
directly to the receiver, along with the receiver environment (stop token,
allocator, etc.). Its completion signatures must be included in the
coroutine's declared `completion_signatures`.

Each `STATIC_CORO_RETURN_SENDER` must be on its own line. Its operation state
is stored in the coroutine frame buffer and cleaned up when it completes.
Returned sender errors are forwarded directly, so they are not limited by
`STATIC_CORO_MAX_ERROR_SIZE`.

Requirements:

- C++20
- The functor must be default-constructible (only for compile-time probing) and
  constructible from the arguments passed to `make_sender`; it may delete copy
  and move constructors
- The functor must provide `static constexpr auto resume(auto &ctx)`; the
  deduced return type is used to discover hoisted local variable storage.
  `noexcept` is optional but changes the exception contract (see
  [Exceptions](#exceptions))
- For `make_sender_with_context`, the lambda must be stateless; when a context
  is supplied it must be default-initializable
- The functor/context state must be usable in a constant expression because it
  is probed at compile time; hoisted local construction and destruction are
  skipped during probing
- `resume` must be `constexpr`, and may either be `noexcept` or throw
- Awaited error types must fit in `STATIC_CORO_MAX_ERROR_SIZE` (32 bytes by
  default) and satisfy the alignment limit
- Ordinary locals cannot survive an await; use `(type, name, init...)`
  declarations in `STATIC_CORO_BEGIN` (see
  [Local variables](#local-variables)) or store state in the functor/context
- Every runtime path must finish with `STATIC_CORO_RETURN_VALUE`,
  `STATIC_CORO_RETURN`, `STATIC_CORO_THROW`, `STATIC_CORO_STOP`, or
  `STATIC_CORO_RETURN_SENDER`. These macros return an internal placeholder
  type, so a path that falls through triggers the compiler's return-type
  warning
- Pass the operation-state argument to `STATIC_CORO_BEGIN`, for example
  `STATIC_CORO_BEGIN(ctx)`

The complete example is in [`examples/sum.cpp`](examples/sum.cpp).

### Exceptions

Exception handling is determined by whether `resume` is declared `noexcept`:

- If `resume` is `noexcept`, the receiver is not required to accept
  `set_error(std::exception_ptr)`. No implicit `exception_ptr` completion is
  generated. If an awaited or returned sender completes with
  `std::exception_ptr`, `std::terminate()` is called instead of propagating
  that error. Non-exception error types are still forwarded normally.
- If `resume` is not `noexcept`, the receiver must accept
  `set_error(std::exception_ptr)`; otherwise compilation fails. Exceptions
  thrown by `resume` are caught and forwarded with `stdexec::set_error` using
  `std::current_exception()`. Add `stdexec::set_error_t(std::exception_ptr)` to
  the sender's completion signatures. A returned sender completing with
  `std::exception_ptr` forwards that error directly to the receiver.

```cpp
struct maybe_throw {
    bool fail = false;

    static constexpr auto resume(auto &ctx) {
        STATIC_CORO_BEGIN(ctx)
        if (ctx.fail)
            throw std::runtime_error("boom");
        STATIC_CORO_RETURN_VALUE(42)
        STATIC_CORO_END
    }
};

using sigs = static_coro::completion_signatures<
    stdexec::set_value_t(int),
    stdexec::set_error_t(std::exception_ptr)>;

auto sndr = static_coro::make_sender<maybe_throw, sigs>();
```

For lambdas passed to `make_sender_with_context`, `context_wrapper::resume`
and `stateless_context_wrapper::resume` are conditionally `noexcept` based on
the lambda invocation, so the same rules apply: a `noexcept` lambda does not
require `exception_ptr` receiver support, while a non-`noexcept` lambda does.

## Thread safety

`static_coro` operation states are not thread-safe. A static coroutine must be
resumed on the thread that is currently driving it; its driver state lives on
that thread's stack and is not synchronized for cross-thread completion. An
await must therefore not complete on a different thread.

In particular, awaiting a scheduler directly is not allowed:

```cpp
// bad code, can not resume on other threads
STATIC_CORO_AWAIT(stdexec::schedule(thread_pool.get_scheduler()));
```

To run work on another thread, return to the original scheduler before the
await completes:

```cpp
// good code
STATIC_CORO_AWAIT(stdexec::get_scheduler() |
                  stdexec::let_value([](auto sched) {
                      return stdexec::starts_on(thread_pool.get_scheduler(), do_work) |
                             stdexec::continues_on(sched);
                  }));
```

As with any stdexec operation state, do not start or resume the coroutine
concurrently from multiple threads.

## Building

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

To use an installed stdexec instead of downloading it:

```sh
cmake -B build -DSTATIC_CORO_FETCH_STDEXEC=OFF -DCMAKE_PREFIX_PATH=/path/to/stdexec
```

## Tests

The test suite uses GoogleTest, which is downloaded automatically when it cannot
be found. It covers:

- value, error, and stopped completion, including arbitrary error types such as
  `int`, `std::error_code`, and custom structs
- synchronous and asynchronous resumption, mixed sync/async execution, and
  stop-token forwarding
- immovable functors constructed in place from `make_sender` arguments
- stateless/contextless lambdas and context lambdas via
  `make_sender_with_context`, including immovable context objects
- composition with sender adaptors (`then`, `when_all`) and nested coroutines
- no-await coroutines, multiple await sender types, and
  `STATIC_CORO_AWAIT_INTO` with single and multiple targets
- exceptions thrown from `resume` (before and after an await, and from context
  lambdas) propagating through `set_error(std::exception_ptr)` when `resume` is
  not `noexcept`
- returned senders via `STATIC_CORO_RETURN_SENDER`, including synchronous and
  asynchronous completion, error/stopped forwarding, downstream receiver
  destroying the operation state, and `noexcept` termination on
  `std::exception_ptr`
- `noexcept resume` with receivers that do not support
  `set_error(std::exception_ptr)`, including non-exception error forwarding
- termination when a `noexcept resume` awaits a sender or returns a sender that
  completes with `std::exception_ptr` (death tests for functors, context
  lambdas, and returned senders)
- compile-fail tests verifying that non-`noexcept` functors and lambdas require
  receivers to support `set_error(std::exception_ptr)`

```sh
ctest --test-dir build --output-on-failure
```

## Installing and consuming

```sh
cmake --install build --prefix /path/to/prefix
```

```cmake
find_package(static_coro CONFIG REQUIRED)
target_link_libraries(my_target PRIVATE static_coro::static_coro)
```

### CMake options

| Option | Default | Description |
| --- | --- | --- |
| `STATIC_CORO_FETCH_STDEXEC` | `ON` | Download stdexec when it cannot be found. |
| `STATIC_CORO_FETCH_GOOGLETEST` | `ON` | Download GoogleTest when the tests are enabled and it cannot be found. |
| `STATIC_CORO_BUILD_EXAMPLES` | `ON` (top-level) | Build the examples. |
| `STATIC_CORO_BUILD_TESTS` | `ON` (top-level) | Build and register tests. |
| `STATIC_CORO_INSTALL` | `ON` (top-level) | Generate install and export rules. |

## License

MIT License. See [LICENSE](LICENSE).
