cmake_minimum_required(VERSION 3.16)
project(cache_algorithms C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(cache_algorithms_lib
        lru.c
        nfu.c
        clocksweep.c
        round-robin.c
        helpers/hash_table/hash_table.c
        helpers/set/set.c)

target_include_directories(cache_algorithms_lib PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR})

if (CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(cache_algorithms_lib PUBLIC -Wall -Wextra -Wpedantic)
endif ()

add_executable(cache_algorithms main.c)
target_link_libraries(cache_algorithms PRIVATE cache_algorithms_lib)

enable_testing()

function(add_cache_test target source)
    add_executable(${target} ${source})
    target_link_libraries(${target} PRIVATE cache_algorithms_lib)
    add_test(NAME ${target} COMMAND ${target})
endfunction()

add_cache_test(test_lru tests/test_lru.c)
add_cache_test(test_nfu tests/test_nfu.c)
add_cache_test(test_clocksweep tests/test_clocksweep.c)
add_cache_test(test_round_robin tests/test_round_robin.c)
add_cache_test(test_hash_table tests/test_hash_table.c)
add_cache_test(test_set tests/test_set.c)
