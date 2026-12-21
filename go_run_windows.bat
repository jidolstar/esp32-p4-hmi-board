@echo off
call "%~dp0tools\project.bat" go run --host windows %*
exit /b %ERRORLEVEL%
