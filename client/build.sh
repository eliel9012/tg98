#!/bin/sh
# Cross-compile TG98.EXE on Linux or macOS with Open Watcom v2 (https://github.com/open-watcom/open-watcom-v2).
# Usage: WATCOM=/path/to/ow ./build.sh
set -e
: "${WATCOM:?set WATCOM to the Open Watcom directory}"
case "$(uname -sm)" in
    "Darwin arm64") BIN=armo64 ;;
    Darwin*) BIN=bino64 ;;
    *) BIN=binl64 ;;
esac
export PATH="$WATCOM/$BIN:$WATCOM/binl:$PATH" INCLUDE="$WATCOM/h:$WATCOM/h/nt"
cd "$(dirname "$0")"
wcl386 -q -cc -bt=nt -l=nt_win -w4 -os -s -fe=TG98.EXE TG98.C wsock32.lib shell32.lib comctl32.lib
wrc -q -bt=nt -r TG98.RC -fo=TG98.RES
wrc -q -bt=nt TG98.RES TG98.EXE
rm -f TG98.o TG98.obj TG98.RES
ls -l TG98.EXE
