@echo off
setlocal
cd /d "%~dp0"
if not exist bin\main\Main.class call build.bat
if errorlevel 1 exit /b 1
java -cp "bin;res" main.Main
