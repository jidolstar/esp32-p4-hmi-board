@echo off
call "%~dp0tools\project.bat" samples build %*
exit /b %ERRORLEVEL%
