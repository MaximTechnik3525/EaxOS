#!/bin/bash
set -e
echo "=== [1/4] Compiling EaxOS source code ==="
nasm -f elf32 entry.asm -o entry.o
gcc -m32 -c kernel.c -o kernel.o -std=gnu99 -ffreestanding -w
gcc -m32 -c ata.c -o ata.o -std=gnu99 -ffreestanding -O2 -w
gcc -m32 -c pci.c -o pci.o -std=gnu99 -ffreestanding -O2 -w
gcc -m32 -c mmu.c -o mmu.o -std=gnu99 -ffreestanding -O2 -w
gcc -m32 -c sb16.c -o sb16.o -std=gnu99 -ffreestanding -O2 -w
nasm -f elf32 ap_boot.asm -o ap_boot.o
gcc -m32 -c smp.c -o smp.o -std=gnu99 -ffreestanding -O2 -w
gcc -m32 -c hda.c -o hda.o -std=gnu99 -ffreestanding -O2 -w

echo "=== [2/4] Linking kernel and demo.elf ==="
ld -m elf_i386 --no-warn-rwx-segments -T linker.ld entry.o ap_boot.o kernel.o ata.o pci.o mmu.o sb16.o smp.o hda.o -o mykernel.bin

gcc -m32 -c demo.c -o demo.o -std=gnu99 -ffreestanding -O2 -w
ld -m elf_i386 --no-warn-rwx-segments -T app.ld demo.o -o demo.elf

echo "=== [3/4] Compiling DOOM port (doom.elf) ==="
rm -f doom/i_main.c doom/w_file_posix.c doom/w_file_win32.c doom/i_allegromusic.c doom/i_allegrosound.c doom/i_sdlmusic.c doom/i_sdlsound.c
rm -rf doom_obj
mkdir -p doom_obj
for f in doom/*.c; do
    base=$(basename "$f" .c)
    gcc -m32 -c "$f" -o "doom_obj/${base}.o" -std=gnu99 -ffreestanding -fno-builtin -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -O2 -w -Idoom
done
LIBGCC=$(gcc -m32 -print-libgcc-file-name)
ld -m elf_i386 --no-warn-rwx-segments -T app.ld doom_obj/*.o "$LIBGCC" -o doom.elf

echo "=== [4/4] Creating the structure and generating a boot disk ==="
mkdir -p iso/boot/grub

cp mykernel.bin iso/boot/
cp demo.elf iso/boot/
cp doom.elf iso/boot/
cp doom1.WAD iso/boot/doom1.wad

cat << 'EOF' > iso/boot/grub/grub.cfg
insmod part_msdos
insmod fat
insmod ext2
insmod all_video
insmod vbe
insmod vga
insmod gfxterm

if loadfont /boot/grub/fonts/unicode.pf2 ; then
    set gfxmode=1920x1080x32,1280x720x32,1280x1024x32,1024x768x32,800x600x32,auto
    set gfxpayload=keep
    terminal_output gfxterm
else
    set gfxmode=1920x1080x32,1280x720x32,1280x1024x32,1024x768x32,800x600x32,auto
    set gfxpayload=keep
    terminal_output gfxterm
fi

set timeout=3
set default=0

menuentry "EaxOS" {
    search --no-floppy --set=root --file /boot/mykernel.bin
    set gfxpayload=keep
    multiboot2 /boot/mykernel.bin
    module2 /boot/demo.elf
    module2 /boot/doom.elf
    module2 /boot/doom1.wad
    boot
}
EOF

grub-mkrescue -o eaxos.iso iso
echo "============================================="
echo " Build completed successfully!"
echo "============================================="
rm -f disk.img
qemu-img create -f raw disk.img 10M
read -p "Audio device? (H - Intel HDA, S - SB16, N - PC Speaker): " USE_SND
SND_OPT="-machine pc,pcspk-audiodev=snd0"
if [ "$USE_SND" = "H" ] || [ "$USE_SND" = "h" ]; then
    SND_OPT="-device intel-hda -device hda-duplex,audiodev=snd0"
    echo "Intel HDA enabled!"
elif [ "$USE_SND" = "S" ] || [ "$USE_SND" = "s" ]; then
    SND_OPT="-machine pc,pcspk-audiodev=snd0 -device sb16,audiodev=snd0"
    echo "Sound Blaster 16 enabled!"
fi
echo "============================================="
echo " EaxOS running in QEMU!"
echo " For debugging, monitor the terminal logs."
echo "============================================="
qemu-system-i386 -enable-kvm -smp 2 -serial stdio -cdrom eaxos.iso -device ahci,id=ahci -drive id=sata0,file=disk.img,format=raw,if=none -device ide-hd,drive=sata0,bus=ahci.0 -m 256M -vga std -audiodev pa,id=snd0 $SND_OPT -netdev user,id=net0 -device rtl8139,netdev=net0