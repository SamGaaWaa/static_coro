#include "test_support.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <optional>
#include <tuple>

namespace
{

std::uint64_t run_loop(std::uint64_t iterations)
{
    auto result = stdexec::sync_wait(static_coro_test::loop_coro{iterations});
    return std::get<0>(*result);
}

// Returns the best (minimum) wall-clock time over several runs.
std::uint64_t best_time_ns(std::uint64_t iterations, int repetitions)
{
    std::uint64_t best = std::numeric_limits<std::uint64_t>::max();

    for (int i = 0; i < repetitions; ++i)
    {
        auto begin = std::chrono::steady_clock::now();
        auto result = run_loop(iterations);
        auto end = std::chrono::steady_clock::now();

        if (result != iterations)
        {
            std::fprintf(stderr, "unexpected result: %llu\n",
                         static_cast<unsigned long long>(result));
            std::exit(EXIT_FAILURE);
        }

        auto elapsed =
            std::chrono::duration_cast<std::chrono::nanoseconds>(end - begin).count();
        if (elapsed < best)
            best = static_cast<std::uint64_t>(elapsed);
    }

    return best;
}

} // namespace

int main(int argc, char **argv)
{
    std::uint64_t iterations = 1'000'000;
    if (argc > 1)
        iterations = std::strtoull(argv[1], nullptr, 10);

    constexpr int repetitions = 5;

    const auto empty_ns = best_time_ns(0, repetitions);
    const auto loop_ns = best_time_ns(iterations, repetitions);

    const double per_await_ns =
        iterations == 0 ? 0.0
                        : static_cast<double>(loop_ns - empty_ns) / static_cast<double>(iterations);

    std::printf("static_coro coroutine switch benchmark\n");
    std::printf("  iterations        : %llu\n", static_cast<unsigned long long>(iterations));
    std::printf("  empty coroutine   : %llu ns\n", static_cast<unsigned long long>(empty_ns));
    std::printf("  await loop        : %llu ns\n", static_cast<unsigned long long>(loop_ns));
    std::printf("  per await/switch  : %.3f ns (awaiting stdexec::just())\n", per_await_ns);

    return EXIT_SUCCESS;
}
