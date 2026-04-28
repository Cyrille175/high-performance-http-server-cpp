include(FetchContent)

FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.14.0
)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

add_executable(hpserver_tests
    test_socket.cpp
    test_parser.cpp
)
target_link_libraries(hpserver_tests
    PRIVATE
        hpserver_lib
        GTest::gtest_main
)

include(GoogleTest)
gtest_discover_tests(hpserver_tests)
