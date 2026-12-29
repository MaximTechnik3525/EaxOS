#!/bin/bash
echo "============================================="
echo " EaxOS запускается в QEMU!"
echo " Для отладки, следите за логами в терминале."
echo "============================================="
read -p "Включить Sound Blaster 16? (1 - да, 0 - только PC Speaker): " USE_SB16

SB16_OPT=""
if [ "$USE_SB16" = "1" ]; then
    SB16_OPT="-device sb16,audiodev=snd0"
fi

qemu-system-i386 -enable-kvm -smp 2 -serial stdio -cdrom eaxos.iso -device ahci,id=ahci -drive id=sata0,file=disk.img,format=raw,if=none -device ide-hd,drive=sata0,bus=ahci.0 -m 256M -vga std -audiodev pa,id=snd0 -machine pc,pcspk-audiodev=snd0 $SB16_OPT -netdev user,id=net0 -device rtl8139,netdev=net0