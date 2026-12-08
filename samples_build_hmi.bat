@echo off
setlocal
pushd "%~dp0" || exit /b 1
call "%~dp0tools\project.bat" build --host hmi --profile sample-suite
set "HMI_EXIT_CODE=%ERRORLEVEL%"
if "%HMI_EXIT_CODE%"=="0" (
  echo Firmware: .pio\build\hmi\sample-suite\hmi-sample-suite\firmware.bin
) else (
  echo HMI sample-suite build failed. Exit code: %HMI_EXIT_CODE%
)
popd
exit /b %HMI_EXIT_CODE%
