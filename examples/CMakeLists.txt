add_executable(static_coro_sum sum.cpp)
target_link_libraries(static_coro_sum PRIVATE static_coro::static_coro)
set_target_properties(static_coro_sum PROPERTIES CXX_EXTENSIONS OFF)

if(TARGET static_coro_v2)
    add_executable(static_coro_sum_v2 sum_v2.cpp)
    target_link_libraries(static_coro_sum_v2 PRIVATE static_coro::v2)
    set_target_properties(
        static_coro_sum_v2
        PROPERTIES
            CXX_STANDARD 20
            CXX_STANDARD_REQUIRED ON
            CXX_EXTENSIONS OFF
    )
else()
    message(STATUS "Skipping static_coro_sum_v2: static_coro_v2 is unavailable")
endif()
