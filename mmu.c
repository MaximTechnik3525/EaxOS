extern unsigned short* real_framebuffer;
void error(char* err);
void int_hex(unsigned int num, char* str);
unsigned int page_directory[1024] __attribute__((aligned(4096)));
unsigned int first_page_tables[32][1024] __attribute__((aligned(4096)));
unsigned int fb_page_table[4][1024] __attribute__((aligned(4096)));
int mmu_enabled = 0;
void serial_putchar(char c);
void serial_print(char* str);
struct idt_entry {
    unsigned short base_lo;
    unsigned short sel;
    unsigned char always0;
    unsigned char flags;
    unsigned short base_hi;
} __attribute__((packed));
struct idt_ptr {
    unsigned short limit;
    unsigned int base;
} __attribute__((packed));
struct idt_entry idt[48];
struct idt_ptr idtp;
void isr_test() {
    error("CPU Exception #DE (INT 0x00): Division by zero!");
}
void init_idt() {
    unsigned short cs = 0;
    __asm__ __volatile__("movw %%cs, %0" : "=r"(cs));
    unsigned int addr = (unsigned int)isr_test;
    idt[0].base_lo = addr & 0xFFFF;
    idt[0].sel = cs;
    idt[0].always0 = 0;
    idt[0].flags = 0x8E;
    idt[0].base_hi = (addr >> 16) & 0xFFFF;
    idtp.limit = sizeof(idt) - 1;
    idtp.base = (unsigned int)&idt;
    __asm__ __volatile__("lidt %0" : : "m"(idtp));
}
void isr_page_fault() {
    unsigned int fault_addr = 0;
    __asm__ __volatile__("movl %%cr2, %0" : "=r"(fault_addr));
    char hex_addr[12];
    int_hex(fault_addr, hex_addr);
    char msg[64] = "CPU Exception #PF (INT 14): Page Fault at ";
    int p = 42;
    for (int i = 0; hex_addr[i] != '\0'; i++) {
        msg[p++] = hex_addr[i];
    }
    msg[p] = '\0';
    error(msg);
}
__asm__(
    ".global isr14_stub\n\t"
    "isr14_stub:\n\t"
    "addl $4, %esp\n\t"
    "call isr_page_fault\n\t"
    "iret\n\t"
);
extern void isr14_stub();
void init_mmu() {
    unsigned short cs = 0;
    __asm__ __volatile__("movw %%cs, %0" : "=r"(cs));
    for (int i = 0; i < 1024; i++) {
        page_directory[i] = 0x00000002;
    }
    for (int t = 0; t < 32; t++) {
        for (int p = 0; p < 1024; p++) {
            unsigned int phys_addr = (t * 0x400000) + (p * 0x1000);
            if (t == 0 && p == 0) {
                first_page_tables[t][p] = 0x00000002;
            }
            else {
                first_page_tables[t][p] = phys_addr | 3;
            }
        }
        page_directory[t] = ((unsigned int)first_page_tables[t]) | 3;
    }
    unsigned int pat_lo = 0, pat_hi = 0;
    __asm__ __volatile__("rdmsr" : "=a"(pat_lo), "=d"(pat_hi) : "c"(0x277));
    pat_lo = (pat_lo & 0xFFFF00FF) | 0x00000100;
    __asm__ __volatile__("wrmsr" : : "a"(pat_lo), "d"(pat_hi), "c"(0x277));
    unsigned int fb_base = ((unsigned int)real_framebuffer) & 0xFFC00000;
    unsigned int fb_dir_idx = fb_base >> 22;
    for (int k = 0; k < 4; k++) {
        for (int p = 0; p < 1024; p++) {
            fb_page_table[k][p] = (fb_base + k * 0x400000 + p * 0x1000) | 0x0B;
        }
        page_directory[fb_dir_idx + k] = ((unsigned int)fb_page_table[k]) | 0x0B;
    }
    unsigned int pf_addr = (unsigned int)isr14_stub;
    idt[14].base_lo = pf_addr & 0xFFFF;
    idt[14].sel = cs;
    idt[14].always0 = 0;
    idt[14].flags = 0x8E;
    idt[14].base_hi = (pf_addr >> 16) & 0xFFFF;
    __asm__ __volatile__(
        "movl %0, %%cr3\n\t"
        "movl %%cr0, %%eax\n\t"
        "orl $0x80000000, %%eax\n\t"
        "movl %%eax, %%cr0"
        :
        : "r"(page_directory)
        : "eax", "memory"
    );
    mmu_enabled = 1;
    if (mmu_enabled == 1) {
        serial_print("\nMMU initialized and enabled!\n");
    }
    else {
        serial_print("\nMMU disabled!\n");
    }
}
unsigned int mmio_page_tables[8][1024] __attribute__((aligned(4096)));
int mmio_pt_count = 0;
void map_mmio_region(unsigned int phys_addr) {
    unsigned int base = phys_addr & 0xFFC00000;
    unsigned int dir_idx = base >> 22;
    if (dir_idx < 32) { return; }
    if ((page_directory[dir_idx] & 1) != 0) { return; }
    if (mmio_pt_count >= 8) { return; }
    unsigned int* pt = mmio_page_tables[mmio_pt_count++];
    for (int p = 0; p < 1024; p++) {
        pt[p] = (base + p * 0x1000) | 0x13;
    }
    page_directory[dir_idx] = ((unsigned int)pt) | 0x13;
    __asm__ __volatile__("movl %%cr3, %%eax; movl %%eax, %%cr3" ::: "eax", "memory");
}
unsigned char inb(unsigned short port);
void outb(unsigned short port, unsigned char data);
volatile unsigned int pit_ticks_ms = 0;
void irq0_handler() {
    pit_ticks_ms++;
    outb(0x20, 0x20);
}
__asm__ (
    ".global irq0_stub\n\t"
    "irq0_stub:\n\t"
    "pushal\n\t"
    "call irq0_handler\n\t"
    "popal\n\t"
    "iret\n\t"
);
extern void irq0_stub();
void init_pit_1000hz() {
    unsigned short cs = 0;
    __asm__ __volatile__("movw %%cs, %0" : "=r"(cs));
    outb(0x20, 0x11);
    outb(0xA0, 0x11);
    outb(0x21, 0x20);
    outb(0xA1, 0x28);
    outb(0x21, 0x04);
    outb(0xA1, 0x02);
    outb(0x21, 0x01);
    outb(0xA1, 0x01);
    outb(0x21, 0xFE);
    outb(0xA1, 0xFF);
    unsigned int addr = (unsigned int)irq0_stub;
    idt[32].base_lo = addr & 0xFFFF;
    idt[32].sel = cs;
    idt[32].always0 = 0;
    idt[32].flags = 0x8E;
    idt[32].base_hi = (addr >> 16) & 0xFFFF;
    unsigned int divisor = 1193;
    outb(0x43, 0x36);
    outb(0x40, (unsigned char)(divisor & 0xFF));
    outb(0x40, (unsigned char)((divisor >> 8) & 0xFF));
    __asm__ __volatile__("sti");
    serial_print("\nPIT 1000Hz timer initialized!\n");
}