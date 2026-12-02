#!/bin/sh
# Cross-compile TG98.EXE on Linux with Open Watcom v2 (https://github.com/open-watcom/open-watcom-v2).
# Usage: WATCOM=/path/to/ow ./build.sh
set -e
: "${WATCOM:?set WATCOM to the Open Watcom directory}"
export PATH="$WATCOM/binl64:$WATCOM/binl:$PATH" INCLUDE="$WATCOM/h:$WATCOM/h/nt"
cd "$(dirname "$0")"
wcl386 -q -cc -bt=nt -l=nt_win -w4 -os -s -fe=TG98.EXE TG98.C wsock32.lib shell32.lib
wrc -q -bt=nt -r TG98.RC -fo=TG98.RES
wrc -q -bt=nt TG98.RES TG98.EXE
rm -f TG98.o TG98.obj TG98.RES
ls -l TG98.EXE
