@echo off
call "%~dp0tools\project.bat" samples run --host windows %*
exit /b %ERRORLEVEL%
