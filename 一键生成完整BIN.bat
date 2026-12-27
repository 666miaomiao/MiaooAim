@echo off
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0" || exit /b 1
call src\tools\windows_idf.cmd package
set "result=%errorlevel%"
popd
if not defined MIAOOAIM_NO_PAUSE pause
exit /b %result%
