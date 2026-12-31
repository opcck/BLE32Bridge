cmake_minimum_required(VERSION 3.22.1)
project(ble32bridge C)

add_executable(ble32bridge ble32_bridge.c)
set_target_properties(ble32bridge PROPERTIES
    PREFIX ""
    SUFFIX ""
    OUTPUT_NAME "libble32bridge.so"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}"
)
target_compile_options(ble32bridge PRIVATE -O2 -Wall -Wextra)
