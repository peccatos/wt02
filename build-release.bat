@echo off
setlocal EnableDelayedExpansion

set "SCRIPT_DIR=%~dp0"
if "%SCRIPT_DIR:~-1%"=="\" set "SCRIPT_DIR=%SCRIPT_DIR:~0,-1%"
set "BUILD_DIR=%SCRIPT_DIR%\build\Desktop-Release"

set "VCVARS="
for %%P in (
  "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat"
  "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat"
  "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvarsall.bat"
  "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
  "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsall.bat"
) do (
  if exist %%~P (
    set "VCVARS=%%~P"
    goto :vcvars_found
  )
)

echo [ERROR] vcvarsall.bat not found. Install Visual Studio Build Tools 2022 (Desktop development with C++).
exit /b 1

:vcvars_found
echo [INFO] Using MSVC env: %VCVARS%
call "%VCVARS%" x64 >nul
if errorlevel 1 (
  echo [ERROR] Failed to initialize MSVC environment.
  exit /b 1
)

set "GENERATOR="
where ninja >nul 2>&1
if %errorlevel%==0 (
  set "GENERATOR=-G Ninja"
) else (
  set "GENERATOR=-G Visual Studio 17 2022 -A x64"
)

set "QT_PREFIX="
for /f "delims=" %%Q in ('where qmake 2^>nul') do (
  set "QMAKE_PATH=%%Q"
  goto :qmake_found
)

for /d %%V in ("C:\Qt\*") do (
  for /d %%D in ("%%~fV\msvc*") do (
    if exist "%%~fD\lib\cmake\Qt6\Qt6Config.cmake" (
      set "QT_PREFIX=%%~fD"
    )
  )
)
goto :qt_done

:qmake_found
for %%D in ("%QMAKE_PATH%") do (
  set "QMAKE_BIN_DIR=%%~dpD"
)
if "%QMAKE_BIN_DIR:~-1%"=="\" set "QMAKE_BIN_DIR=%QMAKE_BIN_DIR:~0,-1%"
for %%D in ("%QMAKE_BIN_DIR%\..") do (
  set "QT_PREFIX=%%~fD"
)

:qt_done
set "CMAKE_QT_ARG="
if defined QT_PREFIX (
  set "CMAKE_QT_ARG=-DCMAKE_PREFIX_PATH=%QT_PREFIX%"
  echo [INFO] Qt detected at: %QT_PREFIX%
  echo [INFO] Using: !CMAKE_QT_ARG!
 ) else (
  echo [WARN] Qt not found automatically. Set CMAKE_PREFIX_PATH or add qmake to PATH.
)

echo [INFO] Configure...
cmake -S "%SCRIPT_DIR%" -B "%BUILD_DIR%" %GENERATOR% -DCMAKE_BUILD_TYPE=Release !CMAKE_QT_ARG!
if errorlevel 1 exit /b 1

echo [INFO] Build...
cmake --build "%BUILD_DIR%" --config Release --parallel
if errorlevel 1 exit /b 1

set "PACKAGE_DIR=%BUILD_DIR%\packages"
if not exist "%PACKAGE_DIR%" mkdir "%PACKAGE_DIR%"

where makensis >nul 2>&1
if %errorlevel%==0 (
  echo [INFO] Build NSIS setup...
  cpack --config "%BUILD_DIR%\CPackConfig.cmake" -C Release -G NSIS -B "%PACKAGE_DIR%"
  if errorlevel 1 exit /b 1
) else (
  echo [WARN] makensis.exe not found. Skipping setup.exe generation.
)

echo [INFO] Build ZIP package...
cpack --config "%BUILD_DIR%\CPackConfig.cmake" -C Release -G ZIP -B "%PACKAGE_DIR%"
if errorlevel 1 exit /b 1

echo [OK] Done.
echo Artifacts:
echo   %PACKAGE_DIR%
exit /b 0
