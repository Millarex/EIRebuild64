@echo off
setlocal
set "EI_ENTRY=%~dp0build-local.ps1"
if "%~1"=="" goto run
if /i "%~1"=="-Tracy" goto tracy
if /i not "%~1"=="-Check" exit /b 2
if not "%~2"=="" exit /b 2
goto run
:tracy
if not "%~2"=="" if /i not "%~2"=="-Check" exit /b 2
if not "%~3"=="" exit /b 2
:run
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%EI_ENTRY%" %1 %2
exit /b %errorlevel%
