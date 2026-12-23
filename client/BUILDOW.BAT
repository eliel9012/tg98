@ECHO OFF
REM Compila o TG98 com o Open Watcom instalado em C:\WATCOM. -cc: compila como C.
SET WATCOM=C:\WATCOM
SET PATH=C:\WATCOM\BINW;%PATH%
SET INCLUDE=C:\WATCOM\H;C:\WATCOM\H\NT
wcl386 -q -cc -bt=nt -l=nt_win -os -s -fe=TG98.EXE TG98.C wsock32.lib shell32.lib comctl32.lib > BUILD.LOG
wrc -q -bt=nt -r TG98.RC -fo=TG98.RES >> BUILD.LOG
wrc -q -bt=nt TG98.RES TG98.EXE >> BUILD.LOG
TYPE BUILD.LOG
