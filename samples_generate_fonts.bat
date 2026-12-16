@echo off
setlocal
pushd "%~dp0" || exit /b 1
if "%~1"=="" call :show_commands
if /i "%~1"=="--check" if "%~2"=="" call :show_commands --check
call :generate %*
set "RESULT=%ERRORLEVEL%"
popd
exit /b %RESULT%

:show_commands
echo Run either of these equivalent commands from the repository root:
echo   .\samples_generate_fonts.bat %*
echo   .\tools\project.bat samples fonts %*
echo.
exit /b 0

:generate
if not exist ".venv\Scripts\python.exe" (
  call tools\project.bat --help >nul
  if errorlevel 1 exit /b 1
)
set "FONT_PYTHON=.venv\Scripts\python.exe"
set "FONT_UV=%USERPROFILE%\.local\bin\uv.exe"
if not exist "%FONT_UV%" set "FONT_UV=uv.exe"
if not exist "tools\assets\typography\node_modules\lv_font_conv\lv_font_conv.js" (
  call npm ci --prefix tools\assets\typography
  if errorlevel 1 exit /b 1
)
"%FONT_PYTHON%" -c "import yaml" 2>nul
if errorlevel 1 (
  "%FONT_UV%" pip install --python "%FONT_PYTHON%" PyYAML==6.0.3
  if errorlevel 1 exit /b 1
)
"%FONT_PYTHON%" tools/assets/typography/generate.py --config samples/suite/i18n/catalog.json %*
if errorlevel 1 exit /b 1
"%FONT_PYTHON%" tools/assets/typography/generate_user.py --config samples/suite/i18n/catalog.json %*
if errorlevel 1 exit /b 1
"%FONT_PYTHON%" tools/assets/embed/embed_manifest_files.py --manifest samples/suite/generated/user_font_manifest.json --root samples/suite --output samples/suite/generated/fonts/embedded_user_fonts.c --symbol hmi_sample_suite_embedded_user_fonts --max-total-bytes 1048576 %*
exit /b %ERRORLEVEL%
