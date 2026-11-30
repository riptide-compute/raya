@echo off
rem Windows launcher for run_benchmark, a bash script: runs it with Git for Windows' bash
rem The test runner starts this on Windows instead of the script.
setlocal
set "RAYA_BASH=%ProgramFiles%\Git\bin\bash.exe"
if not exist "%RAYA_BASH%" set "RAYA_BASH=bash"
rem bash takes the script path with forward slashes (the script splits it at /).
set "RAYA_SCRIPT=%~dp0run_benchmark"
"%RAYA_BASH%" "%RAYA_SCRIPT:\=/%" %*
exit /b %errorlevel%
