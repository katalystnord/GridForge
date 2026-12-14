@echo off
rem Windows' fakeprog: says its version when asked, as fakeprog does.
if "%~1"=="--version" goto version
exit /b 2
:version
echo fakeprog 3.1.4 (built for a test)
exit /b 0
