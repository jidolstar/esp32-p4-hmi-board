@echo off
call "%~dp0tools\project.bat" samples prepare %*
exit /b %ERRORLEVEL%
