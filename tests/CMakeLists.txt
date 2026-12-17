find_package(GTest CONFIG QUIET)

if(NOT TARGET GTest::gtest_main)
    if(NOT STATIC_CORO_FETCH_GOOGLETEST)
        message(
            FATAL_ERROR
            "GoogleTest was not found. Install it and point CMAKE_PREFIX_PATH at it, "
            "or configure with -DSTATIC_CORO_FETCH_GOOGLETEST=ON."
        )
    endif()

    set(BUILD_GMOCK OFF)
    set(INSTALL_GTEST OFF)

    include(FetchContent)
    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.18.0.tar.gz
        URL_HASH SHA256=6e3191c1455468b3fc35a417fb565c1c5071aee1b7e7f85e30cf48a98d37d8b5
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SYSTEM
    )
    FetchContent_MakeAvailable(googletest)
endif()

add_executable(static_coro_tests compile_time_test.cpp runtime_test.cpp)
target_link_libraries(static_coro_tests PRIVATE static_coro::static_coro GTest::gtest_main)
set_target_properties(static_coro_tests PROPERTIES CXX_EXTENSIONS OFF)

include(GoogleTest)
gtest_discover_tests(static_coro_tests)

if(TARGET static_coro_v2)
    add_executable(static_coro_v2_tests v2_test.cpp)
    target_link_libraries(static_coro_v2_tests PRIVATE static_coro::v2 GTest::gtest_main)
    set_target_properties(
        static_coro_v2_tests
        PROPERTIES
            CXX_STANDARD 20
            CXX_STANDARD_REQUIRED ON
            CXX_EXTENSIONS OFF
    )
    gtest_discover_tests(static_coro_v2_tests)
else()
    message(STATUS "Skipping static_coro_v2_tests: static_coro_v2 is unavailable")
endif()

add_executable(static_coro_benchmark_switch benchmark_switch.cpp)
target_link_libraries(static_coro_benchmark_switch PRIVATE static_coro::static_coro)
set_target_properties(static_coro_benchmark_switch PROPERTIES CXX_EXTENSIONS OFF)

add_test(NAME static_coro.benchmark_switch COMMAND static_coro_benchmark_switch)
set_tests_properties(static_coro.benchmark_switch PROPERTIES LABELS "benchmark")
