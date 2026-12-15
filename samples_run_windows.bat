@echo off
setlocal
pushd "%~dp0" || exit /b 1
call "%~dp0tools\project.bat" run --host windows --profile sample-suite --board jc8012p4a1
set "HMI_EXIT_CODE=%ERRORLEVEL%"
if not "%HMI_EXIT_CODE%"=="0" (
  echo Windows sample-suite execution failed. Exit code: %HMI_EXIT_CODE%
)
popd
exit /b %HMI_EXIT_CODE%
