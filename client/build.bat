@echo off
setlocal
cd /d "%~dp0"
if not exist bin mkdir bin
dir /s /b src\*.java > bin\sources.txt
javac -encoding UTF-8 -d bin -sourcepath src @bin\sources.txt
if errorlevel 1 exit /b 1
echo Client build succeeded -^> client\bin
