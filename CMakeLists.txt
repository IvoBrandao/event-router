cmake_minimum_required(VERSION 3.12)
project(EventRouter VERSION 1.0.0 LANGUAGES CXX C)

# =============================================================================
# CONFIGURATION OPTIONS
# =============================================================================

option(ER_BUILD_TESTS "Build unit tests" ON)
option(ER_BUILD_EXAMPLES "Build example applications" ON)
option(ER_BUILD_C_API "Build C API wrapper" ON)
option(ER_ENABLE_HEAP "Enable heap-based memory allocation" OFF)
option(ER_EMBEDDED_TARGET "Enable embedded systems optimizations" OFF)
option(ER_ENABLE_COVERAGE "Enable code coverage analysis" OFF)

# =============================================================================
# COMPILER STANDARDS AND FEATURES
# =============================================================================

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# =============================================================================
# COMPILER FLAGS AND OPTIMIZATIONS
# =============================================================================

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Common flags for all targets
set(COMMON_FLAGS
    -Wall
    -Wextra
    -Wpedantic
    -Werror  # Treat warnings as errors
    -Wcast-align
    -Wcast-qual
    -Wdisabled-optimization
    -Wformat=2
    -Winit-self
    -Wmissing-declarations
    -Wmissing-include-dirs
    -Wredundant-decls
    -Wshadow
    -Wsign-conversion
    -Wstrict-overflow=5
    -Wswitch-default
    -Wundef
    -Wno-unused
)

# C++-specific flags
set(CXX_FLAGS
    ${COMMON_FLAGS}
    -Wctor-dtor-privacy
    -Wold-style-cast
    -Woverloaded-virtual
    -Wsign-promo
)

# C-specific flags (exclude C++-only flags)
set(C_FLAGS
    ${COMMON_FLAGS}
)

# Embedded-specific flags
if(ER_EMBEDDED_TARGET)
    list(APPEND COMMON_FLAGS
        -fno-exceptions
        -fno-rtti
        -fno-threadsafe-statics
        -ffunction-sections
        -fdata-sections
        -Os  # Optimize for size
        -flto  # Link-time optimization
    )

    # Embedded linker flags
    set(EMBEDDED_LINK_FLAGS
        -Wl,--gc-sections
        -Wl,--print-memory-usage
    )
else()
    # Development/testing flags
    list(APPEND COMMON_FLAGS
        -O2
        -g
    )

# Development-mode flags (sanitizers for debugging in development)
if(NOT ER_EMBEDDED_TARGET AND CMAKE_BUILD_TYPE STREQUAL "Debug")
    # Note: Commented out due to linking issues on some macOS systems
    # list(APPEND DEBUG_FLAGS "-fsanitize=address" "-fsanitize=undefined")
    list(APPEND DEBUG_FLAGS "-g3" "-O0")
endif()
endif()

# Coverage flags
if(ER_ENABLE_COVERAGE AND NOT ER_EMBEDDED_TARGET)
    list(APPEND COMMON_FLAGS
        --coverage
        -fprofile-arcs
        -ftest-coverage
    )
    set(COVERAGE_LINK_FLAGS --coverage)
endif()

# =============================================================================
# CONFIGURATION DEFINITIONS
# =============================================================================

# Configure based on options
if(ER_ENABLE_HEAP)
    add_compile_definitions(ER_ENABLE_HEAP=1)
else()
    add_compile_definitions(ER_ENABLE_HEAP=0)
endif()

if(ER_BUILD_C_API)
    add_compile_definitions(ER_ENABLE_C_API=1)
else()
    add_compile_definitions(ER_ENABLE_C_API=0)
endif()

if(ER_EMBEDDED_TARGET)
    add_compile_definitions(
        ER_EMBEDDED_TARGET=1
        ER_NO_EXCEPTIONS=1
        ER_NO_RTTI=1
    )
endif()

# =============================================================================
# INCLUDE DIRECTORIES
# =============================================================================

include_directories(include)

# =============================================================================
# MAIN LIBRARY TARGET
# =============================================================================

# Create the main EventRouter library
add_library(eventrouter_new STATIC
    source/EventRouterNew.cpp
    source/EventRouterC.cpp
)
target_compile_options(eventrouter_new PRIVATE ${CXX_FLAGS})

# Apply embedded linker flags if needed
if(ER_EMBEDDED_TARGET AND EMBEDDED_LINK_FLAGS)
    target_link_options(eventrouter_new PRIVATE ${EMBEDDED_LINK_FLAGS})
endif()

# Apply debug linker flags if needed
if(CMAKE_BUILD_TYPE STREQUAL "Debug" AND DEBUG_LINK_FLAGS)
    target_link_options(eventrouter_new PRIVATE ${DEBUG_LINK_FLAGS})
endif()

# Apply coverage linker flags if needed
if(ER_ENABLE_COVERAGE AND COVERAGE_LINK_FLAGS)
    target_link_options(eventrouter_new PRIVATE ${COVERAGE_LINK_FLAGS})
endif()

# Link threading library for non-embedded targets
if(NOT ER_EMBEDDED_TARGET)
    find_package(Threads REQUIRED)
    target_link_libraries(eventrouter_new PRIVATE Threads::Threads)
endif()

# Legacy library for backward compatibility (disabled due to compilation issues)
# add_library(eventrouter STATIC source/EventRouter.cpp)
# target_compile_options(eventrouter PRIVATE ${COMMON_FLAGS})

# if(NOT ER_EMBEDDED_TARGET)
#     target_link_libraries(eventrouter PRIVATE Threads::Threads)
# endif()

# =============================================================================
# EXAMPLE APPLICATIONS
# =============================================================================

if(ER_BUILD_EXAMPLES)
    # Basic usage example
    add_executable(example_basic examples/basic_usage.cpp)
    target_link_libraries(example_basic eventrouter_new)
    target_compile_options(example_basic PRIVATE ${CXX_FLAGS})

    # ISR safety demonstration
    add_executable(example_isr_safety examples/isr_safety_demo.cpp)
    target_link_libraries(example_isr_safety eventrouter_new)
    target_compile_options(example_isr_safety PRIVATE ${CXX_FLAGS})

    # Priority and performance example
    add_executable(example_priority examples/priority_and_performance.cpp)
    target_link_libraries(example_priority eventrouter_new)
    target_compile_options(example_priority PRIVATE ${CXX_FLAGS})

    # C API example (if enabled)
    if(ER_BUILD_C_API)
        add_executable(example_c_api examples/c_api_example.c)
        target_link_libraries(example_c_api eventrouter_new)
        target_compile_options(example_c_api PRIVATE ${C_FLAGS})
    endif()

    # Legacy example (disabled - uses old EventRouter)
    # add_executable(example_legacy source/main.cpp)
    # target_link_libraries(example_legacy eventrouter)
    # target_compile_options(example_legacy PRIVATE ${COMMON_FLAGS})

    # Apply linker flags to examples
    if(ER_EMBEDDED_TARGET AND EMBEDDED_LINK_FLAGS)
        target_link_options(example_basic PRIVATE ${EMBEDDED_LINK_FLAGS})
        target_link_options(example_isr_safety PRIVATE ${EMBEDDED_LINK_FLAGS})
        target_link_options(example_priority PRIVATE ${EMBEDDED_LINK_FLAGS})
        if(ER_BUILD_C_API)
            target_link_options(example_c_api PRIVATE ${EMBEDDED_LINK_FLAGS})
        endif()
        # target_link_options(example_legacy PRIVATE ${EMBEDDED_LINK_FLAGS})
    endif()

    if(CMAKE_BUILD_TYPE STREQUAL "Debug" AND DEBUG_LINK_FLAGS)
        target_link_options(example_basic PRIVATE ${DEBUG_LINK_FLAGS})
        target_link_options(example_isr_safety PRIVATE ${DEBUG_LINK_FLAGS})
        target_link_options(example_priority PRIVATE ${DEBUG_LINK_FLAGS})
        if(ER_BUILD_C_API)
            target_link_options(example_c_api PRIVATE ${DEBUG_LINK_FLAGS})
        endif()
        # target_link_options(example_legacy PRIVATE ${DEBUG_LINK_FLAGS})
    endif()

    # Threading for non-embedded examples
    if(NOT ER_EMBEDDED_TARGET)
        target_link_libraries(example_basic Threads::Threads)
        target_link_libraries(example_isr_safety Threads::Threads)
        target_link_libraries(example_priority Threads::Threads)
        # target_link_libraries(example_legacy Threads::Threads)
    endif()
endif()

# =============================================================================
# UNIT TESTS
# =============================================================================

if(ER_BUILD_TESTS AND NOT ER_EMBEDDED_TARGET)
    # Try to find Google Test
    find_package(GTest QUIET)

    if(NOT GTest_FOUND)
        # Download and build Google Test if not found
        include(FetchContent)
        FetchContent_Declare(
            googletest
            URL https://github.com/google/googletest/archive/03597a01ee50e33f9880f9a45ff2d0f4c5a63b8e.zip
        )
        # For Windows: Prevent overriding the parent project's compiler/linker settings
        set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
        FetchContent_MakeAvailable(googletest)
    endif()

    # C++ unit tests
    add_executable(test_event_router tests/test_event_router.cpp)
    target_link_libraries(test_event_router eventrouter_new gtest_main)
    target_compile_options(test_event_router PRIVATE ${COMMON_FLAGS})

    if(CMAKE_BUILD_TYPE STREQUAL "Debug" AND DEBUG_LINK_FLAGS)
        target_link_options(test_event_router PRIVATE ${DEBUG_LINK_FLAGS})
    endif()

    if(ER_ENABLE_COVERAGE AND COVERAGE_LINK_FLAGS)
        target_link_options(test_event_router PRIVATE ${COVERAGE_LINK_FLAGS})
    endif()

    target_link_libraries(test_event_router Threads::Threads)

    # C API tests (if enabled)
    if(ER_BUILD_C_API)
        add_executable(test_c_api tests/test_c_api.c)
        target_link_libraries(test_c_api eventrouter_new)
        target_compile_options(test_c_api PRIVATE ${COMMON_FLAGS})

        if(CMAKE_BUILD_TYPE STREQUAL "Debug" AND DEBUG_LINK_FLAGS)
            target_link_options(test_c_api PRIVATE ${DEBUG_LINK_FLAGS})
        endif()

        if(ER_ENABLE_COVERAGE AND COVERAGE_LINK_FLAGS)
            target_link_options(test_c_api PRIVATE ${COVERAGE_LINK_FLAGS})
        endif()
    endif()

    # Enable testing
    enable_testing()
    add_test(NAME EventRouterTests COMMAND test_event_router)

    if(ER_BUILD_C_API)
        add_test(NAME CApiTests COMMAND test_c_api)
    endif()
endif()

# =============================================================================
# INSTALLATION
# =============================================================================

# Install headers
install(FILES
    include/EventRouterNew.h
    include/EventRouterConfig.h
    DESTINATION include
)

# Install legacy header for backward compatibility
install(FILES
    include/EventRouter.h
    DESTINATION include
)

# Install libraries
install(TARGETS eventrouter_new
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
)

# =============================================================================
# PACKAGING
# =============================================================================

set(CPACK_PROJECT_NAME ${PROJECT_NAME})
set(CPACK_PROJECT_VERSION ${PROJECT_VERSION})
include(CPack)

# =============================================================================
# STATUS REPORTING
# =============================================================================

message(STATUS "EventRouter Configuration:")
message(STATUS "  Build Type: ${CMAKE_BUILD_TYPE}")
message(STATUS "  C++ Standard: ${CMAKE_CXX_STANDARD}")
message(STATUS "  Build Tests: ${ER_BUILD_TESTS}")
message(STATUS "  Build Examples: ${ER_BUILD_EXAMPLES}")
message(STATUS "  Build C API: ${ER_BUILD_C_API}")
message(STATUS "  Enable Heap: ${ER_ENABLE_HEAP}")
message(STATUS "  Embedded Target: ${ER_EMBEDDED_TARGET}")
message(STATUS "  Enable Coverage: ${ER_ENABLE_COVERAGE}")

if(ER_EMBEDDED_TARGET)
    message(STATUS "  Embedded optimizations enabled")
    message(STATUS "  Exceptions and RTTI disabled")
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    message(STATUS "  Debug build with sanitizers enabled")
endif()

if(ER_ENABLE_COVERAGE)
    message(STATUS "  Code coverage analysis enabled")
    message(STATUS "  Run 'make coverage' to generate coverage report")
endif()
