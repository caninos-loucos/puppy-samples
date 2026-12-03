cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(atb1113_uart_bridge)

add_subdirectory(../lib/atb1113 ${CMAKE_CURRENT_BINARY_DIR}/atb1113)
target_link_libraries(app PRIVATE atb1113)
target_sources(app PRIVATE src/main.c)
target_include_directories(app PRIVATE src)
target_compile_options(app PRIVATE -Wall -Wextra -Werror)
