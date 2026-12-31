MB2_MAGIC    equ 0xE85250D6
MB2_ARCH     equ 0
MB2_LEN      equ (mb2_end - mb2_start)
MB2_CHECKSUM equ -(MB2_MAGIC + MB2_ARCH + MB2_LEN)
section .multiboot_header
align 8
mb2_start:
    dd MB2_MAGIC
    dd MB2_ARCH
    dd MB2_LEN
    dd MB2_CHECKSUM
    align 8
    dw 5
    dw 0
    dd 20
    dd 1920
    dd 1080
    dd 32
    align 8
    dw 0
    dw 0
    dd 8
mb2_end:
section .text
global _start
_start:
    mov esp, stack_space
    push eax
    push ebx
    extern kmain
    call kmain
.halt:
    hlt
    jmp .halt
section .bss
align 16
stack_bottom:
    resb 16384
stack_space: