cmake_minimum_required(VERSION 3.28)

project(
    static_coro
    VERSION 0.1.0
    DESCRIPTION "C++20 static coroutine without heap allocation"
    LANGUAGES CXX
)

include(GNUInstallDirs)

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------
option(
    STATIC_CORO_FETCH_STDEXEC
    "Download stdexec with FetchContent when find_package cannot locate it"
    ON
)
option(
    STATIC_CORO_FETCH_GOOGLETEST
    "Download GoogleTest with FetchContent when the tests are enabled and it cannot be found"
    ON
)
option(
    STATIC_CORO_BUILD_EXAMPLES
    "Build the static_coro examples"
    ${PROJECT_IS_TOP_LEVEL}
)
option(
    STATIC_CORO_BUILD_TESTS
    "Build the static_coro tests"
    ${PROJECT_IS_TOP_LEVEL}
)
option(
    STATIC_CORO_INSTALL
    "Generate the install rules for static_coro"
    ${PROJECT_IS_TOP_LEVEL}
)

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------
find_package(stdexec CONFIG QUIET)

if(NOT stdexec_FOUND)
    if(NOT STATIC_CORO_FETCH_STDEXEC)
        message(
            FATAL_ERROR
            "stdexec was not found. Install it and point CMAKE_PREFIX_PATH at it, "
            "or configure with -DSTATIC_CORO_FETCH_STDEXEC=ON."
        )
    endif()

    # Only build the stdexec library itself, not its examples or tests.
    set(STDEXEC_BUILD_EXAMPLES OFF)
    set(STDEXEC_BUILD_TESTS OFF)
    set(STDEXEC_BUILD_DOCS OFF)
    set(STDEXEC_INSTALL OFF)

    include(FetchContent)
    FetchContent_Declare(
        stdexec
        URL https://github.com/NVIDIA/stdexec/archive/refs/tags/v0.11.0.tar.gz
        URL_HASH SHA256=6dbc47da4cbc0ca50bbcf6812eb63a195de298f5091ffbc55d30074d81ee91a4
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SYSTEM
    )
    FetchContent_MakeAvailable(stdexec)
endif()

if(TARGET STDEXEC::stdexec)
    set(STATIC_CORO_STDEXEC_TARGET STDEXEC::stdexec)
else()
    message(
        FATAL_ERROR
        "The stdexec package was found but does not provide the "
        "'STDEXEC::stdexec' target."
    )
endif()

# ---------------------------------------------------------------------------
# Library
# ---------------------------------------------------------------------------
add_library(static_coro INTERFACE)
add_library(static_coro::static_coro ALIAS static_coro)

target_compile_features(static_coro INTERFACE cxx_std_20)
target_include_directories(
    static_coro
    INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
# When stdexec comes from FetchContent it is a normal (non-imported) target and
# therefore cannot be part of static_coro's install export set. Keep the
# dependency out of the installed target; static_coroConfig.cmake attaches the
# imported STDEXEC::stdexec target after find_dependency(stdexec).
target_link_libraries(
    static_coro
    INTERFACE
        $<BUILD_INTERFACE:${STATIC_CORO_STDEXEC_TARGET}>
)

# C++20 API built on abbreviated function templates. It links the C++20
# library for the shared operation-state machinery.
add_library(static_coro_v2 INTERFACE)
add_library(static_coro::v2 ALIAS static_coro_v2)
target_link_libraries(static_coro_v2 INTERFACE static_coro)
target_compile_features(static_coro_v2 INTERFACE cxx_std_20)
set_target_properties(static_coro_v2 PROPERTIES EXPORT_NAME v2)

# ---------------------------------------------------------------------------
# Examples / tests
# ---------------------------------------------------------------------------
if(STATIC_CORO_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

if(STATIC_CORO_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ---------------------------------------------------------------------------
# Installation
# ---------------------------------------------------------------------------
if(STATIC_CORO_INSTALL)
    include(CMakePackageConfigHelpers)

    set(STATIC_CORO_CMAKE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/static_coro")

    install(
        TARGETS static_coro static_coro_v2
        EXPORT static_coroTargets
    )
    install(
        DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    )
    install(
        EXPORT static_coroTargets
        FILE static_coroTargets.cmake
        NAMESPACE static_coro::
        DESTINATION "${STATIC_CORO_CMAKE_INSTALL_DIR}"
    )

    configure_package_config_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/static_coroConfig.cmake.in"
        "${CMAKE_CURRENT_BINARY_DIR}/static_coroConfig.cmake"
        INSTALL_DESTINATION "${STATIC_CORO_CMAKE_INSTALL_DIR}"
    )
    write_basic_package_version_file(
        "${CMAKE_CURRENT_BINARY_DIR}/static_coroConfigVersion.cmake"
        VERSION "${PROJECT_VERSION}"
        COMPATIBILITY SameMajorVersion
    )

    install(
        FILES
            "${CMAKE_CURRENT_BINARY_DIR}/static_coroConfig.cmake"
            "${CMAKE_CURRENT_BINARY_DIR}/static_coroConfigVersion.cmake"
        DESTINATION "${STATIC_CORO_CMAKE_INSTALL_DIR}"
    )
endif()
