@echo off
setlocal
if "%~1"=="" (
  echo Usage: %~nx0 COM13 1>&2
  exit /b 2
)
call "%~dp0tools\project.bat" upload --profile sample-suite --board jc1060p470c --port "%~1"
exit /b %ERRORLEVEL%
