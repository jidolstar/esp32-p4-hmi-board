@echo off
setlocal
set "FONT_LAUNCHER=go"
set "FONT_OWNER=apps/go"
set "FONT_EMBED_SYMBOL=hmi_go_embedded_user_fonts"
set "FONT_EMBED_LIMIT=1048576"
call "%~dp0tools\profile_fonts.bat" %*
exit /b %ERRORLEVEL%
