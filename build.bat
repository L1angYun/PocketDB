@echo off
rem Build PocketDB with gcc (works even when the path contains Chinese characters)
if not exist build mkdir build
gcc -std=c11 -Wall -Wextra -o build\pocketdb.exe src\main.c src\cli.c src\parser.c src\executor.c src\storage.c src\common.c
if %errorlevel% neq 0 (
    echo Build failed.
    exit /b 1
)
echo Build OK: build\pocketdb.exe
