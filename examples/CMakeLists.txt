add_executable(static_coro_sum sum.cpp)
target_link_libraries(static_coro_sum PRIVATE static_coro::static_coro)
set_target_properties(
    static_coro_sum
    PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
)
