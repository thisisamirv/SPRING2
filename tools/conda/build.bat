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

cmake -S . -B build-conda -G Ninja ^
%CMAKE_ARGS% ^
-DCMAKE_BUILD_TYPE=Release ^
-DCMAKE_INSTALL_PREFIX="%PREFIX%" ^
-DCMAKE_INSTALL_BINDIR=Library/bin ^
-DCMAKE_INSTALL_LIBDIR=Library/lib ^
-DSPRING_ENABLE_COMPILER_CACHE=OFF ^
-DSPRING_BUNDLE_RUNTIME_LIBS=OFF
if errorlevel 1 (
  if exist build-conda\CMakeFiles\CMakeConfigureLog.yaml type build-conda\CMakeFiles\CMakeConfigureLog.yaml
  exit /b 1
)

cmake --build build-conda --parallel %CPU_COUNT%
if errorlevel 1 exit /b 1

cmake --install build-conda
if errorlevel 1 exit /b 1

endlocal
