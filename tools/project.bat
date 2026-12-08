@echo off
setlocal
for %%I in ("%~dp0..") do set "PROJECT_ROOT=%%~fI"
set "PROJECT_PYTHON=%PROJECT_ROOT%\.venv\Scripts\python.exe"
if exist "%PROJECT_PYTHON%" goto run

set "PROJECT_UV=%USERPROFILE%\.local\bin\uv.exe"
if exist "%PROJECT_UV%" goto create
for %%I in (uv.exe) do set "PROJECT_UV=%%~$PATH:I"
if not defined PROJECT_UV (
  echo uv.exe is required to create the project Python environment. 1>&2
  exit /b 1
)

:create
set "UV_PYTHON_INSTALL_DIR=%PROJECT_ROOT%\.local\python"
"%PROJECT_UV%" venv --no-project --managed-python --python 3.12 "%PROJECT_ROOT%\.venv"
if errorlevel 1 exit /b %ERRORLEVEL%

:run
"%PROJECT_PYTHON%" -E "%PROJECT_ROOT%\tools\project.py" %*
exit /b %ERRORLEVEL%
