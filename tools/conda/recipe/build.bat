@echo off

set "CXXFLAGS=%CXXFLAGS% /openmp:llvm"

rem Prefer conda-forge nasm over tools/host vendored binaries (same as build.sh).
set "SPRING_NASM_ARG="
if defined BUILD_PREFIX (
  if exist "%BUILD_PREFIX%\Library\bin\nasm.exe" (
    set "SPRING_NASM_ARG=-DSPRING_NASM_EXECUTABLE=%BUILD_PREFIX%\Library\bin\nasm.exe"
  ) else if exist "%BUILD_PREFIX%\bin\nasm.exe" (
    set "SPRING_NASM_ARG=-DSPRING_NASM_EXECUTABLE=%BUILD_PREFIX%\bin\nasm.exe"
  )
)

cmake -S . -B build-conda -G Ninja ^
%CMAKE_ARGS% ^
-DCMAKE_BUILD_TYPE=Release ^
-DCMAKE_INSTALL_PREFIX="%PREFIX%" ^
-DCMAKE_INSTALL_BINDIR=Library\bin ^
-DCMAKE_INSTALL_LIBDIR=Library\lib ^
-DSPRING_ENABLE_COMPILER_CACHE=OFF ^
%SPRING_NASM_ARG%
if errorlevel 1 exit /b 1

cmake --build build-conda --parallel %CPU_COUNT%
if errorlevel 1 exit /b 1

cmake --install build-conda
if errorlevel 1 exit /b 1
