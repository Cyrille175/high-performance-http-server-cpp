cmake_minimum_required(VERSION 3.20)
project(hpserver
    VERSION 0.1.0
    DESCRIPTION "High-performance HTTP server in C++20"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(HPSERVER_BUILD_TESTS "Build unit tests"        ON)
option(HPSERVER_ENABLE_ASAN "Enable AddressSanitizer" OFF)
option(HPSERVER_ENABLE_TSAN "Enable ThreadSanitizer"  OFF)

# ---------- warnings ----------
add_library(hpserver_warnings INTERFACE)
target_compile_options(hpserver_warnings INTERFACE
    -Wall -Wextra -Wpedantic
    -Wshadow -Wconversion -Wnon-virtual-dtor
    -Wold-style-cast -Wcast-align -Wunused
    -Woverloaded-virtual -Wnull-dereference
    -Wdouble-promotion -Wformat=2
)

# ---------- sanitizers ----------
if(HPSERVER_ENABLE_ASAN)
    add_compile_options(-fsanitize=address -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=address)
endif()
if(HPSERVER_ENABLE_TSAN)
    add_compile_options(-fsanitize=thread -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=thread)
endif()

# ---------- assets ----------
# We embed homepage.html into a generated header so the binary is
# self-contained — no static/ directory at runtime.
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(HPSERVER_ASSET_FILES
    ${CMAKE_SOURCE_DIR}/assets/homepage.html
)
set(HPSERVER_GENERATED_DIR ${CMAKE_BINARY_DIR}/generated)
set(HPSERVER_ASSETS_HEADER ${HPSERVER_GENERATED_DIR}/assets.hpp)

add_custom_command(
    OUTPUT  ${HPSERVER_ASSETS_HEADER}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${HPSERVER_GENERATED_DIR}
    COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_SOURCE_DIR}/scripts/embed_assets.py
            ${HPSERVER_ASSETS_HEADER}
            ${HPSERVER_ASSET_FILES}
    DEPENDS ${HPSERVER_ASSET_FILES}
            ${CMAKE_SOURCE_DIR}/scripts/embed_assets.py
    COMMENT "Embedding assets into ${HPSERVER_ASSETS_HEADER}"
    VERBATIM
)
add_custom_target(hpserver_assets DEPENDS ${HPSERVER_ASSETS_HEADER})

# ---------- library ----------
add_library(hpserver_lib
    src/net/socket.cpp
    src/net/epoll.cpp
    src/http/method.cpp
    src/http/request.cpp
    src/http/parser.cpp
    src/http/response.cpp
    src/server/connection.cpp
    src/server/event_loop.cpp
    src/server/worker.cpp
    src/server/thread_pool.cpp
    src/util/metrics.cpp
)
target_include_directories(hpserver_lib PUBLIC include)
target_link_libraries(hpserver_lib PUBLIC hpserver_warnings pthread)

# ---------- executable ----------
add_executable(hpserver src/main.cpp)
add_dependencies(hpserver hpserver_assets)
target_include_directories(hpserver PRIVATE ${HPSERVER_GENERATED_DIR})
target_link_libraries(hpserver PRIVATE hpserver_lib)

# ---------- tests ----------
if(HPSERVER_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

message(STATUS "hpserver build configuration:")
message(STATUS "  Build type     : ${CMAKE_BUILD_TYPE}")
message(STATUS "  C++ standard   : ${CMAKE_CXX_STANDARD}")
message(STATUS "  Build tests    : ${HPSERVER_BUILD_TESTS}")
message(STATUS "  ASan           : ${HPSERVER_ENABLE_ASAN}")
message(STATUS "  TSan           : ${HPSERVER_ENABLE_TSAN}")
