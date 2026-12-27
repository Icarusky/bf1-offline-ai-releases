@echo off
setlocal

set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" (
    echo [ERROR] vcvars64.bat not found at "%VCVARS%"
    exit /b 1
)

echo [0/4] Syncing latest read-only v04_brain baseline into v05_brain (with v0.5 ABI/Hook-O/ExtraLink patches)...
python -X utf8 ..\scripts\v05_port_sync.py
if errorlevel 1 (
    echo [ERROR] v05_port_sync.py failed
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
set "CORE_SRCS=src\v05_runtime.cpp src\v04_cu_observer.cpp src\vu_combat.cpp src\targeting_aggro.cpp src\l1_director.cpp src\brain_core.cpp src\tactical_phase2.cpp %BRAIN_SRC%\l2_shadow_path.cpp src\l3_steering.cpp src\p1_team_supply.cpp %BRAIN_SRC%\auto_spot.cpp src\bot_identity.cpp %BRAIN_SRC%\tactical_atlas.cpp src\terrain_map.cpp %BRAIN_SRC%\brain_telemetry.cpp"

echo [1/4] Compiling FULL misaka v0.5 bf1_ai_brain_v05.dll (20 infantry hooks + runtime MisakaAbiConfig)...
cl %COMMON_FLAGS% /DBRAIN_BUILD_DLL /LD %CORE_SRCS% /Foobj\ /Fe:bin\bf1_ai_brain_v05.dll /link /IMPLIB:obj\bf1_ai_brain_v05.lib
if errorlevel 1 (
    echo [ERROR] Failed to build bf1_ai_brain_v05.dll
    exit /b 1
)

echo [2/4] Checking PE exports (Brain_GetSharedState + Brain_GetAbiConfig)...
dumpbin /nologo /EXPORTS bin\bf1_ai_brain_v05.dll | findstr /C:"Brain_"
if errorlevel 1 (
    echo [ERROR] No Brain_* exports found in bf1_ai_brain_v05.dll
    exit /b 1
)
dumpbin /nologo /EXPORTS bin\bf1_ai_brain_v05.dll | findstr /C:"Brain_GetAbiConfig" >nul
if errorlevel 1 (
    echo [ERROR] Brain_GetAbiConfig export missing in bf1_ai_brain_v05.dll
    exit /b 1
)

echo [3/4] Building and running v0.5 full BrainCore test suite (v05_tests.cpp)...
cl %COMMON_FLAGS% %CORE_SRCS% tests\v05_tests.cpp /Foobj_test\ /Fe:bin\v05_tests.exe
if errorlevel 1 (
    echo [ERROR] Failed to build v05_tests.exe
    exit /b 1
)

bin\v05_tests.exe
if not "%ERRORLEVEL%"=="0" (
    echo [ERROR] v05_tests.exe failed with exit code %ERRORLEVEL%
    exit /b 1
)

echo [SUCCESS] Full misaka v0.5 infantry brain DLL (bf1_ai_brain_v05.dll) and all tests passed.
endlocal
