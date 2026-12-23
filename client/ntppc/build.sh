#!/bin/sh
# Gera o TG98.EXE para Windows NT 4.0 PowerPC em client/ntppc/build. Precisa de docker (imagem devkitpro/devkitppc, pelo GCC),
# python3 e Open Watcom v2 (só os cabeçalhos do Windows). Uso: WATCOM=/pasta/do/open-watcom ./build.sh
set -e
: "${WATCOM:?aponte WATCOM para a pasta do Open Watcom}"
cd "$(dirname "$0")"; mkdir -p build
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD/..:/src" -v "$WATCOM/h:/ow:ro" devkitpro/devkitppc:latest sh /src/ntppc/compile.sh /src/ntppc/build
python3 elf2pe.py build/TG98.elf imports.txt build/TG98.EXE ../TG98.RC
ls -l build/TG98.EXE
