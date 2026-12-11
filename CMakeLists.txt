cmake_minimum_required(VERSION 3.20)
project(lift8080 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT LLVM_DIR)
    find_program(LLVM_CONFIG_EXECUTABLE
        NAMES llvm-config
        HINTS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin
        REQUIRED
    )
    execute_process(
        COMMAND "${LLVM_CONFIG_EXECUTABLE}" --cmakedir
        OUTPUT_VARIABLE LLVM_DIR
        OUTPUT_STRIP_TRAILING_WHITESPACE
        COMMAND_ERROR_IS_FATAL ANY
    )
endif()
find_package(LLVM REQUIRED CONFIG)

add_executable(lift8080 src/main.cpp src/disassembler.cpp src/lifter.cpp)
target_include_directories(lift8080 PRIVATE includes)
target_include_directories(lift8080 SYSTEM PRIVATE ${LLVM_INCLUDE_DIRS})
separate_arguments(LLVM_DEFINITIONS_LIST NATIVE_COMMAND "${LLVM_DEFINITIONS}")
list(TRANSFORM LLVM_DEFINITIONS_LIST REPLACE "^-D" "")
target_compile_definitions(lift8080 PRIVATE ${LLVM_DEFINITIONS_LIST})
target_link_libraries(lift8080 PRIVATE LLVM)
