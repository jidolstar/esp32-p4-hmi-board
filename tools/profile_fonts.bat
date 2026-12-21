@echo off
setlocal
pushd "%~dp0.." || exit /b 1
if "%~1"=="" call :show_commands
if /i "%~1"=="--check" if "%~2"=="" call :show_commands --check
call :generate %*
set "RESULT=%ERRORLEVEL%"
popd
exit /b %RESULT%

:show_commands
echo Run either of these equivalent commands from the repository root:
echo   .\%FONT_LAUNCHER%_generate_fonts.bat %*
echo   .\tools\project.bat %FONT_LAUNCHER% fonts %*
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
"%FONT_PYTHON%" tools/assets/typography/generate.py --config "%FONT_OWNER%/i18n/catalog.json" %*
if errorlevel 1 exit /b 1
if not defined FONT_EMBED_SYMBOL exit /b 0
"%FONT_PYTHON%" tools/assets/typography/generate_user.py --config "%FONT_OWNER%/i18n/catalog.json" %*
if errorlevel 1 exit /b 1
"%FONT_PYTHON%" tools/assets/embed/embed_manifest_files.py --manifest "%FONT_OWNER%/generated/user_font_manifest.json" --root "%FONT_OWNER%" --output "%FONT_OWNER%/generated/fonts/embedded_user_fonts.c" --symbol "%FONT_EMBED_SYMBOL%" --max-total-bytes "%FONT_EMBED_LIMIT%" %*
exit /b %ERRORLEVEL%
