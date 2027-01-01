void map_mmio_region(unsigned int phys_addr);
void sleep(unsigned int ms);
void serial_print(char* str);
void sb16_hw_play(unsigned int sample, unsigned int length);
void sb16_start_ring();
unsigned char inb(unsigned short port);
void outb(unsigned short port, unsigned char data);
extern unsigned char audio_buffer[32768];
volatile const unsigned char* ring_src_ptr = 0;
volatile unsigned int ring_src_len = 0;
volatile int ring_new_job = 0;
extern unsigned char ap_trampoline_start[];
extern unsigned char ap_trampoline_end[];
#define LAPIC_BASE 0xFEE00000
#define LAPIC_ID 0x0020
#define LAPIC_SVR 0x00F0
#define LAPIC_ICR0 0x0300
#define LAPIC_ICR1 0x0310
#define AUDIO_QUEUE_SIZE 4
typedef struct {
    unsigned char data[30720];
    unsigned int length;
    unsigned int sample_rate;
    volatile int ready;
} audio_job_t;
audio_job_t audio_queue[AUDIO_QUEUE_SIZE];
volatile unsigned int aq_head = 0;
volatile unsigned int aq_tail = 0;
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
extern unsigned int page_directory[1024];
extern int mmu_enabled;
void hda_tick();
void ap_main() {
    if (mmu_enabled == 1) {
        __asm__ __volatile__(
            "movl %0, %%cr3\n\t"
            "movl %%cr0, %%eax\n\t"
            "orl $0x80000000, %%eax\n\t"
            "movl %%eax, %%cr0"
            :
            : "r"(page_directory)
            : "eax", "memory"
        );
    }
    smp_ap_running = 1;
    while (1) {
        hda_tick();
        if (aq_tail != aq_head) {
            unsigned int idx = aq_tail % AUDIO_QUEUE_SIZE;
            if (audio_queue[idx].ready == 1) {
                unsigned int len = audio_queue[idx].length;
                unsigned int rate = audio_queue[idx].sample_rate;
                for (unsigned int i = 0; i < len; i++) {
                    audio_buffer[2048 + i] = audio_queue[idx].data[i];
                }
                audio_queue[idx].ready = 0;
                aq_tail++;
                sb16_hw_play(rate, len);
            }
        }
        else {
            __asm__ __volatile__("pause");
        }
    }
}
int init_smp() {
    for (int i = 0; i < AUDIO_QUEUE_SIZE; i++) {
        audio_queue[i].ready = 0;
    }
    aq_head = 0; aq_tail = 0;
    map_mmio_region(LAPIC_BASE);
    lapic_write(LAPIC_SVR, lapic_read(LAPIC_SVR) | 0x1FF);
    unsigned int tramp_size = (unsigned int)(ap_trampoline_end - ap_trampoline_start);
    unsigned char* dst = (unsigned char*)0x8000;
    for (unsigned int i = 0; i < tramp_size; i++) {
        dst[i] = ap_trampoline_start[i];
    }
    lapic_write(LAPIC_ICR0, 0x000C4500);
    sleep(10);
    lapic_write(LAPIC_ICR0, 0x000C4608);
    sleep(3);
    if (smp_ap_running == 0) {
        lapic_write(LAPIC_ICR0, 0x000C4608);
        sleep(10);
    }
    if (smp_ap_running == 1) {
        serial_print("\nSMP: Core 1 (AP) booted and running audio thread!\n");
        return 1;
    }
    serial_print("\nSMP: Single-core mode (Core 1 not detected)!\n");
    return 0;
}