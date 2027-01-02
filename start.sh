#!/bin/bash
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