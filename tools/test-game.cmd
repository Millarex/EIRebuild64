@echo off
setlocal
rem Windows PowerShell must not inherit the module path of PowerShell 7 terminals.
set "PSModulePath="
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0test-game.ps1" %*
exit /b %errorlevel%
