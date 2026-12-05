cmake_minimum_required(VERSION 3.10)
project(PocketDB VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# 打开常用警告，尽早发现问题
if(MSVC)
    add_compile_options(/W4 /utf-8)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
    add_compile_options(-Wall -Wextra)
endif()

add_executable(pocketdb
    src/main.c
    src/cli.c
    src/parser.c
    src/executor.c
    src/storage.c
    src/common.c
)

# 解析层单元测试，只依赖 parser 和 common
add_executable(test_parser
    tests/test_parser.c
    src/parser.c
    src/common.c
)
target_include_directories(test_parser PRIVATE src)
