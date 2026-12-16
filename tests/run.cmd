@echo off
cd /d "%~dp0.."
set "PATH=C:\msys64\ucrt64\bin;%PATH%"
if not exist bin mkdir bin
gcc -std=c11 -Wall -Wextra tests\test.c -o bin\check.exe -lws2_32 -static && bin\check.exe
