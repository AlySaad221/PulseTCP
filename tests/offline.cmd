@echo off
setlocal
cd /d "%~dp0.."
set "PATH=C:\msys64\ucrt64\bin;%PATH%"
if not exist bin mkdir bin
gcc -std=c11 -Wall -Wextra -Werror tests\offline.c -o bin\offline.exe -lws2_32 -static && bin\offline.exe
