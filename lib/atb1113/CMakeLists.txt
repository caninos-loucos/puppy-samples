# Self-contained Puppy client: no ATB firmware tree or serial CLI dependency.
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/include")
execute_process(COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_LIST_DIR}/generate_diag.py"
  "${CMAKE_CURRENT_LIST_DIR}/src/wire/puppy_diag.h"
  "${CMAKE_CURRENT_BINARY_DIR}/include/atb_diag_fields.h"
  "${CMAKE_CURRENT_BINARY_DIR}/include/atb_diag_names.h"
  COMMAND_ERROR_IS_FATAL ANY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_LIST_DIR}/src/wire/puppy_diag.h" "${CMAKE_CURRENT_LIST_DIR}/generate_diag.py")
add_library(atb1113 STATIC src/atb_uart.c src/atb_protocol.c src/atb_client.c src/atb_mode.c
  src/atb_hw_reset.c
  src/atb_api.c src/atb_ble_name.c src/atb_central.c src/atb_adc.c src/atb_pm.c src/atb_ble_model.c src/wire/puppy_protocol.c)
target_link_libraries(atb1113 PUBLIC zephyr_interface PRIVATE kernel)
target_include_directories(atb1113 PUBLIC include "${CMAKE_CURRENT_BINARY_DIR}/include"
  PRIVATE src src/wire)
target_compile_options(atb1113 PRIVATE -Wall -Wextra -Werror)
