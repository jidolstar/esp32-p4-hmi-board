@echo off
call "%~dp0tools\project.bat" go run --host hmi %*
exit /b %ERRORLEVEL%
