#!/bin/sh
# Makes ../src/alive_bin.h. Only needed after changing something here. Needs devkitARM and Python 3.
# LOG=1: alive.c also keeps its last step in a file, to find out what goes wrong on a console.
set -e
cd "$(dirname "$0")"
T=$DEVKITARM/bin/arm-none-eabi
O=${OUT:-build}
mkdir -p "$O"
F="-mbig-endian -mcpu=arm926ej-s -marm -mno-unaligned-access -Os -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -nostdlib -Wall -Wextra ${LOG:+-DALIVE_LOG}"
for base in 0x139A8000 0x13968000; do
    $T-gcc $F -T alive.ld -Wl,--defsym=BASE=$base start.S alive.c -lgcc -o "$O/alive-$base.elf"
    $T-objcopy -O binary -j .text "$O/alive-$base.elf" "$O/alive-$base.text"
    $T-objcopy -O binary -j .data "$O/alive-$base.elf" "$O/alive-$base.data"
    $T-nm "$O/alive-$base.elf" > "$O/alive-$base.sym"
done
$T-gcc $F -T insert.ld insert.S insert.c -o "$O/insert.elf"
$T-objcopy -O binary "$O/insert.elf" "$O/insert.bin"
$T-nm "$O/insert.elf" > "$O/insert.sym"
# For Wii mode: this one has alive.c with it, so its size has to be known
size=0
for f in "$O"/alive-0x*.text "$O"/alive-0x*.data; do size=$((size + $(wc -c < "$f"))); done
# (armv5t: no instructions for two words at once, the stack may not be aligned for them)
$T-gcc $F -mcpu=arm10tdmi -T reload.ld -Wl,--defsym=PAYLOAD_SIZE=$(((size + 40 + 31) / 32 * 32)) reload.S reload.c -o "$O/reload.elf"
$T-objcopy -O binary "$O/reload.elf" "$O/reload.bin"
$T-nm "$O/reload.elf" > "$O/reload.sym"
# The boot programs of games from the Wii U Menu, and of Wii mode
$T-gcc $F -DWII_VC -Wl,-Ttext=0xFFFF64E4 boot.S -o "$O/boot.elf"
$T-gcc $F -Wl,-Ttext=0xFFFF630C boot.S -o "$O/boot-wii.elf"
for name in boot boot-wii; do
    $T-objcopy -O binary -j .text "$O/$name.elf" "$O/$name.bin"
    $T-nm "$O/$name.elf" > "$O/$name.sym"
done
python pack.py "$O" ../src/alive_bin.h
