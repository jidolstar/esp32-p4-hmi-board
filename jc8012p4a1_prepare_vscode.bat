@echo off
setlocal
call "%~dp0tools\project.bat" prepare --host hmi --profile sample-suite --board jc8012p4a1
set "HMI_EXIT_CODE=%ERRORLEVEL%"
if "%HMI_EXIT_CODE%"=="0" echo PlatformIO environment: hmi-jc8012p4a1-sample-suite
exit /b %HMI_EXIT_CODE%
