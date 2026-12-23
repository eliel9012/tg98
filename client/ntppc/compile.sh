#!/bin/sh
# Roda no contêiner devkitpro/devkitppc: compile.sh PASTA-DE-SAÍDA. /src é client/, /ow são os cabeçalhos do Open Watcom.
set -e
P=/opt/devkitpro/devkitPPC/bin/powerpc-eabi-; T=/src/ntppc; O=$1
W='-Wall -Wno-unknown-pragmas -Wno-misleading-indentation -Wno-format -Wno-unused -Wno-stringop-truncation -Wno-comment -Wno-return-type'
${P}gcc -mcpu=603 -mlittle -mcall-aixdesc -mno-eabi -mno-sdata -mhard-float -mstrict-align -mno-multiple -mno-pointers-to-nested-functions \
    -mtraceback=no -ffixed-r13 -std=gnu11 -O2 -ffreestanding -fshort-wchar -fsigned-char -fno-strict-aliasing -fno-asynchronous-unwind-tables \
    -fno-tree-loop-distribute-patterns -ffp-contract=off -fms-extensions $W \
    -D_M_PPC=1 -D_WIN32=1 -DWINVER=0x0400 -D_WIN32_WINNT=0x0400 -D_WIN32_IE=0x0300 \
    -D__stdcall= -D__cdecl= -D_stdcall= -D_cdecl= -D'__declspec(x)=' -D_export= -D__int64='long long' \
    -I"$T/include" -isystem /ow/nt -I/src -S -o "$O/main.raw.s" "$T/main.c"
# O GCC põe no TOC de uma função estática o endereço do código (.nome) onde a ABI quer o descritor (nome), e deixa a base do
# TOC para o linker: aqui ela é o começo de uma seção própria. O nop depois de chamar o Windows vira a volta do TOC do programa.
{ printf '\t.section ".toc","aw"\n.LCTOC1:\n'; sed -e 's/\.section\t"\.got",/.section\t".toc",/' -e 's/_GLOBAL_OFFSET_TABLE_/.LCTOC1/' "$O/main.raw.s"; } |
    awk '/^\t\.section/ { was = now; now = $2 } /^\t\.previous/ { now = was } /^\t\.(text|data)/ { now = $1 }
         now !~ /got1/ && /^\t\.long[ \t]\.[A-Za-z_]/ && $2 !~ /^\.L[A-Z]*[0-9]/ { $0 = "\t.long " substr($2, 2) } { print }' > "$O/main.s"
${P}as -mlittle -mppc -o "$O/main.o" "$O/main.s"
${P}nm -u "$O/main.o" | awk '{print $2}' | sort > "$O/undefined"
# Uma ponte para cada função do Windows: guarda o TOC, pega endereço e TOC no descritor importado e salta.
awk 'FNR == NR { if (!/^#/ && NF == 2) dll[$2] = $1; next }
     { n = substr($1, 2); if (substr($1, 1, 1) != "." || !(n in dll)) { print "sem import: " $1 > "/dev/stderr"; bad = 1; next }
       printf "\t.section \".toc\",\"aw\"\n.LCI_%s:\t.long __imp_%s\n\t.section .text\n\t.align 2\n\t.type .%s,@function\n.%s:\tlwz 11,.LCI_%s-.LCTOC1(2)\n\tstw 2,20(1)\n\tlwz 11,0(11)\n\tlwz 0,0(11)\n\tlwz 2,4(11)\n\tmtctr 0\n\tbctr\n\t.size .%s,.-.%s\n", n, n, n, n, n, n, n
       slots[dll[n]] = slots[dll[n]] sprintf("\t.globl __imp_%s\n__imp_%s:\t.long 0\n", n, n) }
     END { print "\t.section .idata,\"aw\""; for (d in slots) print slots[d] "\t.long 0"; exit bad }' "$T/imports.txt" "$O/undefined" > "$O/bridge.s"
awk 'FNR == NR { api[$1] = 1; next } call && /^\tnop/ { $0 = "\tlwz 2,20(1)" } { call = /^\tbl \./ && ($2 in api); print }' "$O/undefined" "$O/main.s" |
    cat - "$O/bridge.s" > "$O/all.s"
${P}as -mlittle -mppc -o "$O/all.o" "$O/all.s"
${P}ld -EL -m elf32lppc --emit-relocs --no-warn-rwx-segments --defsym IMAGE_BASE=0x400000 -T "$T/program.ld" -o "$O/TG98.elf" "$O/all.o"
