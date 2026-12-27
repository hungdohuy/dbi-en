#!/bin/sh
# Compile ui.c for the Switch into ui.dat. Only needed after changing ui.c.
# Needs clang, ld.lld and llvm-objcopy.
set -e
cd "$(dirname "$0")"
t=$(mktemp -d)
clang --target=aarch64-none-elf -mcpu=cortex-a57 -mno-outline-atomics -O2 -ffreestanding -fno-builtin -fno-pic \
    -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -Wall -Werror -c ui.c -o "$t/ui.o"
clang --target=aarch64-none-elf -c start.s -o "$t/start.o"
ld.lld -T ui.ld --fatal-warnings -o "$t/ui.elf" "$t/start.o" "$t/ui.o"
llvm-objcopy -O binary -j .text "$t/ui.elf" ui.dat
llvm-readelf -SW "$t/ui.elf" | grep -E 'text|bss'
rm -r "$t"
