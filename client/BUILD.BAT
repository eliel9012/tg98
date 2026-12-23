@ECHO OFF
REM Compila o TG98 no Windows 98 com o GCC do Dev-C++ (ou rode BUILDOW.BAT para o Open Watcom).
REM -x c: o GCC trata .C maiusculo como C++.
SET PATH=C:\DEV-CPP\BIN;%PATH%
windres TG98.RC -O coff -o TG98RES.O > BUILD.LOG 2>&1
gcc -x c -Wall -O2 -s -o TG98.EXE TG98.C -x none TG98RES.O -mwindows -lwsock32 -lshell32 -lcomctl32 >> BUILD.LOG 2>&1
TYPE BUILD.LOG
IF EXIST TG98.EXE ECHO Pronto: TG98.EXE
