@echo off
call "%~dp0tools\project.bat" go prepare %*
exit /b %ERRORLEVEL%
