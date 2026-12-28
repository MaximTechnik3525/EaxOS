void map_mmio_region(unsigned int phys_addr);
void sleep(unsigned int ms);
void serial_print(char* str);
void sb16_hw_play(unsigned int sample, unsigned int length);
extern unsigned char ap_trampoline_start[];
extern unsigned char ap_trampoline_end[];
#define LAPIC_BASE 0xFEE00000
#define LAPIC_ID 0x0020
#define LAPIC_SVR 0x00F0
#define LAPIC_ICR0 0x0300
#define LAPIC_ICR1 0x0310
volatile int smp_ap_running = 0;
volatile int sb_job_pending = 0;
volatile unsigned int sb_job_sample = 0;
volatile unsigned int sb_job_length = 0;
static inline void lapic_write(unsigned int reg, unsigned int val) {
    *(volatile unsigned int*)(LAPIC_BASE + reg) = val;
}
static inline unsigned int lapic_read(unsigned int reg) {
    return *(volatile unsigned int*)(LAPIC_BASE + reg);
}
void ap_main() {
    smp_ap_running = 1;
    while (1) {
        if (sb_job_pending == 1) {
            unsigned int s = sb_job_sample;
            unsigned int l = sb_job_length;
            sb_job_pending = 0;
            sb16_hw_play(s, l);
        }
        __asm__ __volatile__("pause");
    }
}
int init_smp() {
    map_mmio_region(LAPIC_BASE);
    lapic_write(LAPIC_SVR, lapic_read(LAPIC_SVR) | 0x1FF);
    unsigned int tramp_size = (unsigned int)(ap_trampoline_end - ap_trampoline_start);
    unsigned char* dst = (unsigned char*)0x8000;
    for (unsigned int i = 0; i < tramp_size; i++) {
        dst[i] = ap_trampoline_start[i];
    }
    lapic_write(LAPIC_ICR1, 1 << 24);
    lapic_write(LAPIC_ICR0, 0x00004500);
    sleep(10);
    lapic_write(LAPIC_ICR1, 1 << 24);
    lapic_write(LAPIC_ICR0, 0x00004608);
    sleep(2);
    if (smp_ap_running == 0) {
        lapic_write(LAPIC_ICR1, 1 << 24);
        lapic_write(LAPIC_ICR0, 0x00004608);
        sleep(10);
    }
    if (smp_ap_running == 1) {
        serial_print("\nSMP: Core 1 (AP) booted and running audio thread!\n");
        return 1;
    }
    serial_print("\nSMP: Single-core mode (Core 1 not detected)!\n");
    return 0;
}