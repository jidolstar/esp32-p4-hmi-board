@echo off
setlocal
echo Equivalent project command: .\tools\project.bat go-release %*
call "%~dp0tools\project.bat" go-release %*
exit /b %ERRORLEVEL%
