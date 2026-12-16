@echo off
setlocal
cd /d "%~dp0"
set "PATH=C:\msys64\ucrt64\bin;%PATH%"
if not exist bin mkdir bin
windres pulse.rc -O coff -o bin\pulse-res.o || exit /b 1
gcc -std=c11 -Wall -Wextra -g -O2 src\main.c src\proxy.c bin\pulse-res.o -o bin\PulseTCP.exe -mwindows -lws2_32 -lgdi32 -luser32 -static
exit /b %errorlevel%
