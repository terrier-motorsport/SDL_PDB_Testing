# Host-side unit tests for the portable hardware-test logic (App/portable).
# Builds with the PC's compiler, NOT the ARM toolchain:
#   cmake -S test -B build-test
#   cmake --build build-test
#   ctest --test-dir build-test --output-on-failure
cmake_minimum_required(VERSION 3.16)
project(hwtest_unit_tests C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(PORTABLE ${CMAKE_CURRENT_SOURCE_DIR}/../App/portable)

add_executable(hwtest_tests
    test_main.c
    test_conv.c
    test_cli.c
    test_can.c
    fake_port.c
    ${PORTABLE}/src/hwt_board.c
    ${PORTABLE}/src/hwt_conv.c
    ${PORTABLE}/src/hwt_cli.c
    ${PORTABLE}/src/hwt_can.c
)
target_include_directories(hwtest_tests PRIVATE ${PORTABLE}/inc ${CMAKE_CURRENT_SOURCE_DIR})
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(hwtest_tests PRIVATE -Wall -Wextra -Werror -fsanitize=address,undefined)
    target_link_options(hwtest_tests PRIVATE -fsanitize=address,undefined)
endif()

enable_testing()
add_test(NAME hwtest_tests COMMAND hwtest_tests)
