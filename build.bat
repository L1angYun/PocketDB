@echo off
rem Build PocketDB with gcc (works even when the path contains Chinese characters)
if not exist build mkdir build
gcc -std=c11 -Wall -Wextra -o build\pocketdb.exe src\main.c src\cli.c src\parser.c src\executor.c src\storage.c src\common.c
if %errorlevel% neq 0 (
    echo Build failed.
    exit /b 1
)
echo Build OK: build\pocketdb.exe

rem Parser unit test, only needs parser.c and common.c
gcc -std=c11 -Wall -Wextra -Isrc -o build\test_parser.exe tests\test_parser.c src\parser.c src\common.c
if %errorlevel% neq 0 (
    echo Test build failed.
    exit /b 1
)
echo Build OK: build\test_parser.exe
