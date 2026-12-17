# static_coro

C++20 static coroutine without heap allocation.

## Requirements

- CMake 3.28 or newer
- A C++20 compiler
- [stdexec](https://github.com/NVIDIA/stdexec) (downloaded automatically by default)

## Usage

`static_coro` is header-only. Include `static_coro.hpp` and link against
`static_coro::static_coro`.

A static coroutine lives inside an operation state that derives from
`static_coro::operation_state_base`. All state that must survive across
suspension points is stored in members of the operation state; the coroutine
body cannot declare local variables. Construct the operation state through
`static_coro::make_op` in `connect`.

```cpp
#include <static_coro.hpp>

#include <cstdint>
#include <iostream>
#include <optional>
#include <type_traits>
#include <utility>

struct sum_sender
{
    using sender_concept = stdexec::sender_tag;
    using completion_signatures =
        stdexec::completion_signatures<stdexec::set_value_t(std::uint64_t)>;

    template <class R>
    struct coro_op : static_coro::operation_state_base<coro_op<R>>
    {
        std::optional<R> r; // Optional so that the probe can default-construct.
        int i = 0;
        std::uint64_t sum = 0;

        STATIC_CORO_BEGIN
            for (; i < 10; ++i)
            {
                STATIC_CORO_AWAIT(stdexec::just(i + 1) |
                                  stdexec::then([this](int x) noexcept { sum += x; }));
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
    stdexec::operation_state auto connect(R &&r) &&
    {
        return static_coro::make_op<coro_op<std::decay_t<R>>>(std::forward<R>(r));
    }
};

int main()
{
    auto [sum] = stdexec::sync_wait(sum_sender{}).value();
    std::cout << sum << '\n'; // 55
}
```

The coroutine body is enclosed by `STATIC_CORO_BEGIN` and `STATIC_CORO_END`.
`STATIC_CORO_AWAIT(sender)` suspends until the sender completes; errors and
stopping propagate to the receiver. Use `STATIC_CORO_RETURN`,
`STATIC_CORO_RETURN_VALUE`, `STATIC_CORO_THROW`, or `STATIC_CORO_STOP` to
complete the enclosing receiver. The same example is available in
[`examples/sum.cpp`](examples/sum.cpp).

## Usage (v2, C++20)

`static_coro_v2.hpp` provides a simplified API based on C++20 abbreviated
function templates. You only define a functor (or a stateless lambda with a
context); the library generates the sender and operation state.

```cpp
#include <static_coro_v2.hpp>

#include <cstdint>
#include <iostream>

using sum_signatures = static_coro_v2::completion_signatures<
    stdexec::set_value_t(std::uint64_t)>;

struct sum_work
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

int main()
{
    auto [sum] = stdexec::sync_wait(
                     static_coro_v2::make_sender<sum_work, sum_signatures>())
                     .value();
    std::cout << sum << '\n'; // 45
}
```

`make_sender` takes the functor type and completion signatures as template
arguments and constructs the functor in place from the function arguments, so
the functor does not need to be movable or copyable:

```cpp
auto sndr = static_coro_v2::make_sender<work, sigs>(constructor_arg1, ...);
```

The completion signatures are used verbatim. They must list every value, error,
and stopped completion the coroutine can produce, including those propagated
from awaited senders. Errors keep their original types, so both error codes and
`std::exception_ptr` work.

### Context lambdas

For a stateless lambda that takes the operation state as a normal parameter,
use `make_sender_with_context<Context, CompletionSignatures>(lambda, ctx_args...)`.
The context holds the coroutine state and is constructed in place from
`ctx_args`:

```cpp
auto sndr = static_coro_v2::make_sender_with_context<
    std::tuple<int, int, std::uint64_t>, sigs>(
    [](auto &ctx) constexpr noexcept {
        auto &[i, max, sum] = ctx.context();
        STATIC_CORO_V2_BEGIN(ctx)
        for (; i < max; ++i) {
            STATIC_CORO_V2_AWAIT(stdexec::just(i + 1) |
                                 stdexec::then([&](int v) noexcept {
                                     sum += static_cast<std::uint64_t>(v);
                                 }));
        }
        STATIC_CORO_V2_RETURN_VALUE(sum)
        STATIC_CORO_V2_END
    },
    0, 10, 0);
```

The lambda must be stateless/default-initializable; the context must be
default-initializable for probing and constructible from the extra arguments.

Requirements:

- C++20
- The functor must be default-constructible (only for compile-time probing) and
  constructible from the arguments passed to `make_sender`; it may delete copy
  and move constructors
- The functor must provide `static constexpr void resume(auto &ctx) noexcept`
- For `make_sender_with_context`, the lambda must be stateless and the context
  must be default-initializable
- Its state must be usable in a constant expression because it is probed at
  compile time
- `resume` must be `constexpr` and `noexcept`
- Awaited error types must fit in `STATIC_CORO_MAX_ERROR_SIZE` (32 bytes by
  default) and satisfy the alignment limit
- State that must survive an await belongs in the functor, not in locals

Link against `static_coro::v2`. The same thread-safety rules as below apply.
`static_coro_v2.hpp` is self-contained and does not include any other
static_coro header. The complete example is in
[`examples/sum_v2.cpp`](examples/sum_v2.cpp).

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

The test suite uses GoogleTest, which is downloaded automatically when it cannot be
found. It covers:

- compile-time checks that a coroutine can await many different sender kinds and
  that the coroutine sender can be composed with `then`, `let_value`, `when_all`,
  `continues_on`, and `starts_on`
- runtime completion through the value, error, and stopped channels, both
  synchronously and asynchronously
- propagation of the receiver's stop token into awaited senders
- stack stability over one million awaits
- the v2 functor API, including value/error/stopped completion, asynchronous
  resumption, stop-token forwarding, nesting, and composition

```sh
ctest --test-dir build --output-on-failure
```

A small coroutine-switch overhead benchmark is built alongside the tests:

```sh
./build/tests/static_coro_benchmark_switch [iterations]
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
