@echo off
rem  build         build the server, the CLI and the benchmark
rem  build test    build and run the unit tests
rem  build bench   build and run the benchmark
rem  build clean   remove all build output
setlocal
cd /d "%~dp0"

if /i "%~1"=="clean" (
    if exist build rmdir /s /q build
    exit /b 0
)

where g++ >nul 2>nul || (
    echo g++ was not found. Install MinGW-w64 and open a new terminal:
    echo   winget install BrechtSanders.WinLibs.POSIX.UCRT
    exit /b 1
)

rem -static puts the C++ runtime into the .exe, so it runs on any Windows PC.
set FLAGS=-std=c++23 -O2 -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Iinclude
set LIBS=-static -lws2_32

if not exist build\obj mkdir build\obj
if exist build\libstreamlog.a del build\libstreamlog.a

for %%f in (src\*.cpp) do if /i not "%%~nf"=="main" (
    echo %%f
    g++ %FLAGS% -c "%%f" -o "build\obj\%%~nf.o" || exit /b 1
    ar rcs build\libstreamlog.a "build\obj\%%~nf.o" || exit /b 1
)
call :program src\main.cpp   streamlog-server || exit /b 1
call :program cli\client.cpp streamlog-cli    || exit /b 1
call :program cli\bench.cpp  streamlog-bench  || exit /b 1

if /i "%~1"=="test" goto test
if /i "%~1"=="bench" (
    build\streamlog-bench --local
    exit /b
)
echo Done. Start the broker with: build\streamlog-server
exit /b 0

:program
echo %1
g++ %FLAGS% %1 -o build\%2.exe build\libstreamlog.a %LIBS%
exit /b

:test
rem GoogleTest is downloaded once and checked against a fixed checksum.
set GTEST=third_party\googletest-1.17.0\googletest
set ARCHIVE=third_party\googletest.tar.gz
if not exist %GTEST%\src\gtest-all.cc (
    if not exist third_party mkdir third_party
    curl -fsSL https://github.com/google/googletest/archive/refs/tags/v1.17.0.tar.gz -o %ARCHIVE% || exit /b 1
    certutil -hashfile %ARCHIVE% SHA256 | findstr /i 65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c >nul || (
        echo The GoogleTest download is damaged.
        exit /b 1
    )
    tar -xzf %ARCHIVE% -C third_party || exit /b 1
)
echo %GTEST%
g++ -std=c++23 -O2 -w -isystem %GTEST%\include -I%GTEST% -c %GTEST%\src\gtest-all.cc -o build\obj\gtest.o || exit /b 1
echo tests\test_streamlog.cpp
g++ %FLAGS% -isystem %GTEST%\include tests\test_streamlog.cpp build\obj\gtest.o -o build\test_streamlog.exe build\libstreamlog.a %LIBS% || exit /b 1
build\test_streamlog
exit /b
