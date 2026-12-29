#!/bin/bash
read -p "Enable Sound Blaster 16? (Y - SB16, N - PC Speaker): " USE_SB16
SB16_OPT=""
if [ "$USE_SB16" = "Y" ] || [ "$USE_SB16" = "y" ]; then
    SB16_OPT="-device sb16,audiodev=snd0"
    echo "Sound Blaster 16 enabled!"
fi
echo "============================================="
echo " EaxOS running in QEMU!"
echo " For debugging, monitor the terminal logs."
echo "============================================="
qemu-system-i386 -enable-kvm -smp 2 -serial stdio -cdrom eaxos.iso -device ahci,id=ahci -drive id=sata0,file=disk.img,format=raw,if=none -device ide-hd,drive=sata0,bus=ahci.0 -m 256M -vga std -audiodev pa,id=snd0 -machine pc,pcspk-audiodev=snd0 $SB16_OPT -netdev user,id=net0 -device rtl8139,netdev=net0