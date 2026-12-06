# Host-side unit tests for the pure-C core (no ESP-IDF needed).
#   cmake -S test/host -B test/host/build && cmake --build test/host/build
#   ctest --test-dir test/host/build --output-on-failure
cmake_minimum_required(VERSION 3.16)
project(kiss_core_tests C)
set(CMAKE_C_STANDARD 11)
set(CORE ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/components/kiss_core)

add_library(kiss_core STATIC
    ${CORE}/kiss.c ${CORE}/ring_buf.c ${CORE}/chunker.c ${CORE}/bridge.c
    ${CORE}/acars.c ${CORE}/nmea_build.c ${CORE}/textcmd.c)
target_include_directories(kiss_core PUBLIC ${CORE}/include)

option(SANITIZE "Build with ASan + UBSan" ON)
add_compile_options(-Wall -Wextra -Werror -g)
if(SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

enable_testing()
foreach(t test_kiss test_ring_buf test_chunker test_bridge test_acars test_nmea
        test_textcmd)
    add_executable(${t} ${t}.c)
    target_link_libraries(${t} kiss_core)
    add_test(NAME ${t} COMMAND ${t})
endforeach()
