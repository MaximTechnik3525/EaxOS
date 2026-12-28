[BITS 16]
section .rodata
global ap_trampoline_start
global ap_trampoline_end
ap_trampoline_start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    o32 lgdt [0x8000 + (ap_gdt_desc - ap_trampoline_start)]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    o32 jmp far [0x8000 + (ap_far_ptr - ap_trampoline_start)]
ap_far_ptr:
    dd 0x8000 + (ap_pm_entry - ap_trampoline_start)
    dw 0x08
align 8
ap_gdt:
    dq 0x0000000000000000
    dq 0x00CF9A000000FFFF
    dq 0x00CF92000000FFFF
ap_gdt_desc:
    dw ap_gdt_desc - ap_gdt - 1
    dd 0x8000 + (ap_gdt - ap_trampoline_start)
[BITS 32]
ap_pm_entry:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, ap_stack_top
    extern ap_main
    mov eax, ap_main
    call eax
.halt:
    hlt
    jmp .halt
ap_trampoline_end:

section .bss
align 16
ap_stack_bottom:
    resb 16384
ap_stack_top: