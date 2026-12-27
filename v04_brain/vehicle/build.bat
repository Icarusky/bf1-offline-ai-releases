@echo off
setlocal enabledelayedexpansion

set "SCRIPT_DIR=%~dp0"
set "BIN_DIR=%SCRIPT_DIR%bin"
set "OBJ_DIR=%SCRIPT_DIR%bin\obj"
set "OBJ_TEST_DIR=%SCRIPT_DIR%bin\obj_test"
set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"

if not exist "%VCVARS%" (
    echo [ERROR] vcvars64.bat not found at "%VCVARS%"
    exit /b 1
)
call "%VCVARS%" >nul 2>&1
if errorlevel 1 exit /b 1

if not exist "%BIN_DIR%" mkdir "%BIN_DIR%"
if not exist "%OBJ_DIR%" mkdir "%OBJ_DIR%"
if not exist "%OBJ_TEST_DIR%" mkdir "%OBJ_TEST_DIR%"

set "COMMON_FLAGS=/nologo /utf-8 /O2 /EHsc /std:c++17 /W4 /WX /I"%SCRIPT_DIR%include""
set "CORE_SRCS="%SCRIPT_DIR%src\v04_vehicle_core.cpp""

echo [1/3] Building bf1_vehicle_brain_v04.dll ...
cl.exe %COMMON_FLAGS% /DV04_VEH_BUILD_DLL /LD %CORE_SRCS% /Fo"%OBJ_DIR%\\" /Fe:"%BIN_DIR%\bf1_vehicle_brain_v04.dll" /link /IMPLIB:"%BIN_DIR%\bf1_vehicle_brain_v04.lib"
if errorlevel 1 exit /b 1

echo [2/3] Building v04_vehicle_tests.exe ...
cl.exe %COMMON_FLAGS% %CORE_SRCS% "%SCRIPT_DIR%tests\v04_vehicle_tests.cpp" /Fo"%OBJ_TEST_DIR%\\" /Fe:"%BIN_DIR%\v04_vehicle_tests.exe"
if errorlevel 1 exit /b 1

echo [3/3] Verifying exports and running tests ...
dumpbin /EXPORTS "%BIN_DIR%\bf1_vehicle_brain_v04.dll"
if errorlevel 1 exit /b 1
"%BIN_DIR%\v04_vehicle_tests.exe"
if errorlevel 1 exit /b 1

echo [OK] V04 Vehicle Brain build and tests passed!
exit /b 0
