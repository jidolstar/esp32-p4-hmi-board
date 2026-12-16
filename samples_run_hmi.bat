@echo off
call "%~dp0tools\project.bat" samples run --host hmi %*
exit /b %ERRORLEVEL%
