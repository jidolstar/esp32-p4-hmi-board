@echo off
setlocal
call "%~dp0tools\project.bat" build --host hmi --profile sample-suite --board jc1060p470c
if errorlevel 1 exit /b %ERRORLEVEL%
echo Firmware: .pio\build\hmi\hmi-jc1060p470c-sample-suite\firmware.bin
