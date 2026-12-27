@echo off
setlocal

set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" (
    echo [ERROR] vcvars64.bat not found at "%VCVARS%"
    exit /b 1
)

call "%VCVARS%" >nul
if errorlevel 1 (
    echo [ERROR] Failed to initialize MSVC x64 environment
    exit /b 1
)

if not exist bin mkdir bin
if not exist obj mkdir obj
if not exist obj_test mkdir obj_test

set "COMMON_FLAGS=/nologo /std:c++17 /O2 /W3 /EHsc /utf-8 /DWIN32_LEAN_AND_MEAN /DNOMINMAX /Icompat /Iinclude"
set "BRAIN_SRC=..\brain\src"
set "CORE_SRCS=src\v04_runtime.cpp src\v04_cu_observer.cpp src\vu_combat.cpp src\targeting_aggro.cpp src\l1_director.cpp src\brain_core.cpp src\tactical_phase2.cpp %BRAIN_SRC%\l2_shadow_path.cpp src\l3_steering.cpp src\p1_team_supply.cpp %BRAIN_SRC%\auto_spot.cpp src\bot_identity.cpp %BRAIN_SRC%\tactical_atlas.cpp src\terrain_map.cpp %BRAIN_SRC%\brain_telemetry.cpp"

echo [1/3] Compiling FULL v0.3->v0.4 bf1_ai_brain_v04.dll (13 modules + v04_runtime)...
cl %COMMON_FLAGS% /DBRAIN_BUILD_DLL /LD %CORE_SRCS% /Foobj\ /Fe:bin\bf1_ai_brain_v04.dll /link /IMPLIB:obj\bf1_ai_brain_v04.lib
if errorlevel 1 (
    echo [ERROR] Failed to build bf1_ai_brain_v04.dll
    exit /b 1
)

echo [2/3] Checking PE exports...
dumpbin /nologo /EXPORTS bin\bf1_ai_brain_v04.dll | findstr /C:"Brain_"
if errorlevel 1 (
    echo [ERROR] No Brain_* exports found in bf1_ai_brain_v04.dll
    exit /b 1
)

echo [3/3] Building and running v0.4 full BrainCore test suite (v04_tests.cpp)...
cl %COMMON_FLAGS% %CORE_SRCS% tests\v04_tests.cpp /Foobj_test\ /Fe:bin\v04_tests.exe
if errorlevel 1 (
    echo [ERROR] Failed to build v04_tests.exe
    exit /b 1
)

bin\v04_tests.exe
if not "%ERRORLEVEL%"=="0" (
    echo [ERROR] v04_tests.exe failed with exit code %ERRORLEVEL%
    exit /b 1
)

echo [SUCCESS] Full v0.4 infantry brain DLL and all tests passed.
endlocal
