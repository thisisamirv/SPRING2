@echo off
setlocal EnableExtensions

if not defined SRC_DIR (
  echo SRC_DIR must be set
  exit /b 1
)
if not defined PREFIX (
  echo PREFIX must be set
  exit /b 1
)
if not defined BUILD_PREFIX (
  echo BUILD_PREFIX must be set
  exit /b 1
)
if not defined CPU_COUNT set "CPU_COUNT=%NUMBER_OF_PROCESSORS%"
if not defined CPU_COUNT set "CPU_COUNT=2"

rem Prefer conda-forge nasm over tools/host vendored binaries (same as build.sh).
set "SPRING_NASM_ARG="
if exist "%BUILD_PREFIX%\Library\bin\nasm.exe" (
  set "SPRING_NASM_ARG=-DSPRING_NASM_EXECUTABLE=%BUILD_PREFIX%/Library/bin/nasm.exe"
) else if exist "%BUILD_PREFIX%\bin\nasm.exe" (
  set "SPRING_NASM_ARG=-DSPRING_NASM_EXECUTABLE=%BUILD_PREFIX%/bin/nasm.exe"
) else (
  echo Expected conda-forge nasm under BUILD_PREFIX
  exit /b 1
)

rem Only add /openmp:llvm when CXXFLAGS does not already mention openmp.
echo;%CXXFLAGS%; | find /I "openmp" >nul
if errorlevel 1 set "CXXFLAGS=%CXXFLAGS% /openmp:llvm"

cmake -S . -B build-conda -G Ninja ^
%CMAKE_ARGS% ^
-DCMAKE_BUILD_TYPE=Release ^
-DCMAKE_INSTALL_PREFIX="%PREFIX%" ^
-DCMAKE_INSTALL_BINDIR=Library/bin ^
-DCMAKE_INSTALL_LIBDIR=Library/lib ^
-DSPRING_ENABLE_COMPILER_CACHE=OFF ^
-DSPRING_BUNDLE_RUNTIME_LIBS=OFF ^
%SPRING_NASM_ARG%
if errorlevel 1 (
  if exist build-conda\CMakeFiles\CMakeConfigureLog.yaml type build-conda\CMakeFiles\CMakeConfigureLog.yaml
  exit /b 1
)

cmake --build build-conda --parallel %CPU_COUNT%
if errorlevel 1 exit /b 1

cmake --install build-conda
if errorlevel 1 exit /b 1

endlocal
