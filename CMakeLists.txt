cmake_minimum_required(VERSION 4.1.2)
project(Scheme_Pro LANGUAGES CXX)

# TODO Subtask 0: configure C++23, libraries, include paths and the executable.
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(SCHEME_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/include")
add_library(UTILITY STATIC
    src/Exception.cpp
    src/Frame.cpp
    src/Datum.cpp
)
target_include_directories(UTILITY
    PUBLIC
        "${SCHEME_INCLUDE_DIR}"
)
add_library(SCHEME_LIB STATIC
    src/Reader.cpp
    src/Analyzer.cpp
    src/Evaluator.cpp
    src/Expander.cpp
)
target_include_directories(SCHEME_LIB
    PUBLIC
        "${SCHEME_INCLUDE_DIR}"
)
target_link_libraries(SCHEME_LIB
    PUBLIC
        UTILITY
)

add_executable(SCHEME_INT
    src/main.cpp
)
target_link_libraries(SCHEME_INT
    PRIVATE
        SCHEME_LIB
)

add_executable(code
    src/oj_main.cpp
)

target_link_libraries(code
    PRIVATE
        SCHEME_LIB
)

set_target_properties(code PROPERTIES
    OUTPUT_NAME code
)

# 如果你们的 OJ 确实要求可执行文件出现在仓库根目录，取消下面注释：
# set_target_properties(code PROPERTIES
#     RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}"
# )

