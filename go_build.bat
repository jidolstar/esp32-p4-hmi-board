@echo off
call "%~dp0tools\project.bat" go build %*
exit /b %ERRORLEVEL%
