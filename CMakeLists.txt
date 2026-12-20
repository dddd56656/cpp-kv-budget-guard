cmake_minimum_required(VERSION 3.20)
project(cpp_kv_budget_guard VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(KVBG_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer on GCC/Clang" OFF)
option(KVBG_BUILD_TESTS "Build unit tests and register CTest smoke suite" ON)

add_library(kvbg_core STATIC
    src/json.cpp
    src/model.cpp
    src/calculator.cpp
    src/rules.cpp
    src/policy.cpp
    src/auditor.cpp
    src/reporter.cpp
    src/demo.cpp
)

target_include_directories(kvbg_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

function(kvbg_apply_warnings target_name)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4 /permissive- /utf-8 /EHsc)
    else()
        target_compile_options(${target_name} PRIVATE -Wall -Wextra -Wpedantic)
        if(KVBG_ENABLE_SANITIZERS)
            target_compile_options(${target_name} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
            target_link_options(${target_name} PRIVATE -fsanitize=address,undefined)
        endif()
    endif()
endfunction()

kvbg_apply_warnings(kvbg_core)

add_executable(kvbg src/main.cpp)
target_link_libraries(kvbg PRIVATE kvbg_core)
kvbg_apply_warnings(kvbg)

if(KVBG_BUILD_TESTS)
    enable_testing()

    add_executable(kvbg_unit_tests tests/unit_tests.cpp)
    target_link_libraries(kvbg_unit_tests PRIVATE kvbg_core)
    kvbg_apply_warnings(kvbg_unit_tests)

    add_test(NAME kvbg_unit_tests COMMAND kvbg_unit_tests)

    add_test(
        NAME kvbg_cli_smoke
        COMMAND ${CMAKE_COMMAND}
            -DKVBG_BIN=$<TARGET_FILE:kvbg>
            -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/smoke_tmp
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_smoke.cmake
    )
endif()
