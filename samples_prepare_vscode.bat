@echo off
setlocal
call "%~dp0tools\project.bat" prepare --host hmi --profile sample-suite --board jc1060p470c
if errorlevel 1 exit /b %ERRORLEVEL%
call "%~dp0jc8012p4a1_prepare_vscode.bat"
exit /b %ERRORLEVEL%
