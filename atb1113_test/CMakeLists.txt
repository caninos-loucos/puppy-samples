cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(atb1113_test)

add_subdirectory(../lib/atb1113 ${CMAKE_CURRENT_BINARY_DIR}/atb1113)
target_link_libraries(app PRIVATE atb1113)
target_include_directories(app PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}")
target_sources(app PRIVATE src/main.c src/atb_adc_tests.c src/atb_tests.c src/atb_central_test.c src/atb_throughput.c src/atb_tput_model.c src/atb_b6.c src/atb_b6_model.c src/atb_val002.c src/atb_val007_model.c src/atb_val001_int.c)
target_compile_options(app PRIVATE -Wall -Wextra -Werror)
