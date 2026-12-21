@echo off
setlocal
set "FONT_LAUNCHER=samples"
set "FONT_OWNER=samples/suite"
set "FONT_EMBED_SYMBOL=hmi_sample_suite_embedded_user_fonts"
set "FONT_EMBED_LIMIT=1048576"
call "%~dp0tools\profile_fonts.bat" %*
exit /b %ERRORLEVEL%
