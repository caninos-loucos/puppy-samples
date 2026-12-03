cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(atb1113_temperature_monitor)

add_subdirectory(../lib/atb1113 ${CMAKE_CURRENT_BINARY_DIR}/atb1113)
target_link_libraries(app PRIVATE atb1113)
target_sources(app PRIVATE
  src/main.c
  src/temperature_protocol.c
  src/aht10/aht10.c
  src/aht10/aht10_math.c
)
target_include_directories(app PRIVATE
  src
  src/aht10
)
target_compile_options(app PRIVATE -Wall -Wextra -Werror)
