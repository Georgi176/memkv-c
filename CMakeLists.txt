cmake_minimum_required(VERSION 3.16)
project(memkv_c C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_library(memkv_core STATIC
    src/store.c
    src/protocol.c
    src/server.c
)
target_include_directories(memkv_core PUBLIC include)
target_compile_options(memkv_core PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_executable(memkv src/main.c)
target_link_libraries(memkv PRIVATE memkv_core)
target_compile_options(memkv PRIVATE -Wall -Wextra -Wpedantic -Werror)

enable_testing()
add_executable(test_memkv tests/test_memkv.c)
target_link_libraries(test_memkv PRIVATE memkv_core)
target_compile_options(test_memkv PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME memkv_unit_tests COMMAND test_memkv)
