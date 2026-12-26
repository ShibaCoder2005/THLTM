@echo off
setlocal
cd /d "%~dp0"
if not exist bin mkdir bin
REM javac tu tim cac lop ma Main dung toi. Khong ghi danh sach duong dan ra file,
REM nen thu muc cha co dau tieng Viet hoac dau cach van build duoc.
javac -encoding UTF-8 -d bin -sourcepath src src\main\Main.java
if errorlevel 1 exit /b 1
echo Client build succeeded -^> client\bin
