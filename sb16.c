unsigned char audio_buffer[32768] __attribute__((aligned(65536)));
int sb16_ready = 0;
extern int hda_ready;
void hda_hw_play(unsigned int rate, unsigned int len);
extern volatile int smp_ap_running;
extern volatile int sb_job_pending;
extern volatile unsigned int sb_job_sample;
extern volatile unsigned int sb_job_length;
void sb16_write(unsigned char reg);
unsigned char inb(unsigned short port);
void outb(unsigned short port, unsigned char data);
void sleep(unsigned int ms);
#define SB_MIXER_ADDR   0x224
#define SB_MIXER_DATA   0x225
#define SB_RESET    0x226
#define SB_READ_DATA    0x22A
#define SB_WRITE_DATA   0x22C
#define SB_READ_STATUS  0x22E
void sb16_volume() {
    outb(SB_MIXER_ADDR, 0x22);
    outb(SB_MIXER_DATA, 0xFF);
    outb(SB_MIXER_ADDR, 0x04);
    outb(SB_MIXER_DATA, 0xFF);
}
int init_sb16() {
    outb(SB_RESET, 1);
    sleep(5);
    outb(SB_RESET, 0);
    sleep(5);
    int timeout = 100000;
    while (((inb(SB_READ_STATUS) & 0x80) == 0) && timeout > 0) {
        timeout--;
    }
    if (timeout == 0) { return 0; }

    if (inb(SB_READ_DATA) == 0xAA) {
        sb16_volume();
        sb16_write(0xD1);
        sb16_ready = 1;
        return 1;
    }
    return 0;
}
#define dma1_mask_reg   0x0A
#define dma1_mode_reg   0x0B
#define dma1_clear_ff_reg   0x0C
#define dma1_ch1_addr_reg   0x02
#define dma1_ch1_count_reg   0x03
#define dma1_ch1_page_reg   0x83
void sb16_write(unsigned char reg){
    int timeout = 100000;
    while ((inb(SB_WRITE_DATA) & 0x80) && timeout > 0) {
        timeout--;
    }
    outb(SB_WRITE_DATA, reg);
}
void setup_dma(unsigned int addr, unsigned int length){
    unsigned int count = length - 1;
    outb(dma1_mask_reg, 0x04 | 1);
    outb(dma1_clear_ff_reg, 0);
    outb(dma1_mode_reg, 0x48 | 1);
    outb(dma1_ch1_addr_reg, (unsigned char)(addr & 0xFF));
    outb(dma1_ch1_addr_reg, (unsigned char)((addr >> 8) & 0xFF));
    outb(dma1_ch1_page_reg, (unsigned char)((addr >> 16) & 0xFF));
    outb(dma1_ch1_count_reg, (unsigned char)(count & 0xFF));
    outb(dma1_ch1_count_reg, (unsigned char)((count >> 8)& 0xFF));
    outb(dma1_mask_reg, 1);
}
void sb16_hw_play(unsigned int sample, unsigned int length) {
    if (hda_ready == 1) {
        hda_hw_play(sample, length);
        return;
    }
    if (sb16_ready == 0 || length == 0 || length > 32768) {
        return;
    }
    inb(0x22E);
    unsigned int addr = (unsigned int)audio_buffer + 2048;
    setup_dma(addr, length);
    sb16_write(0x41);
    sb16_write((unsigned char)((sample >> 8) & 0xFF));
    sb16_write((unsigned char)(sample & 0xFF));
    sb16_write(0xC0);
    sb16_write(0x00);
    unsigned int block_size = length - 1;
    sb16_write((unsigned char)(block_size & 0xFF));
    sb16_write((unsigned char)((block_size >> 8) & 0xFF));
    inb(SB_READ_STATUS);
}
void sb16_start_ring() {
    if (hda_ready == 1) { return; }
    if (sb16_ready == 0) { return; }
    for (int i = 0; i < 2048; i++) {
        audio_buffer[i] = 128;
    }
    unsigned int addr = (unsigned int)audio_buffer;
    unsigned int count = 2048 - 1;
    outb(dma1_mask_reg, 0x04 | 1);
    outb(dma1_clear_ff_reg, 0);
    outb(dma1_mode_reg, 0x58 | 1);
    outb(dma1_ch1_addr_reg, (unsigned char)(addr & 0xFF));
    outb(dma1_ch1_addr_reg, (unsigned char)((addr >> 8) & 0xFF));
    outb(dma1_ch1_addr_reg, (unsigned char)((addr >> 16) & 0xFF));
    outb(dma1_ch1_count_reg, (unsigned char)(count & 0xFF));
    outb(dma1_ch1_count_reg, (unsigned char)((count >> 8) & 0xFF));
    outb(dma1_mask_reg, 1);
    sb16_write(0x41);
    sb16_write((11025 >> 8) & 0xFF);
    sb16_write(11025 & 0xFF);
    sb16_write(0xC6);
    sb16_write(0x00);
    unsigned int half = 1024 - 1;
    sb16_write(half & 0xFF);
    sb16_write((half >> 8) & 0xFF);
}
#define AUDIO_QUEUE_SIZE 4
typedef struct {
    unsigned char data[30720];
    unsigned int length;
    unsigned int sample_rate;
    volatile int ready;
} audio_job_t;
extern audio_job_t audio_queue[AUDIO_QUEUE_SIZE];
extern volatile unsigned int aq_head;
extern volatile unsigned int aq_tail;
void sb16_enqueue_pcm(const unsigned char* src, unsigned int length, unsigned int rate) {
    if (sb16_ready == 0 || length == 0 || length > 30720) { return; }
    if (rate == 0) { rate = 11025; }
    if (hda_ready == 1) {
        for (unsigned int i = 0; i < length; i++) {
            audio_buffer[2048 + i] = src[i];
        }
        hda_hw_play(rate, length);
        return;
    }
    if (smp_ap_running == 1) {
        if ((aq_head - aq_tail) >= AUDIO_QUEUE_SIZE) { return; }
        unsigned int idx = aq_head % AUDIO_QUEUE_SIZE;
        for (unsigned int i = 0; i < length; i++) {
            audio_queue[idx].data[i] = src[i];
        }
        audio_queue[idx].length = length;
        audio_queue[idx].sample_rate = rate;
        audio_queue[idx].ready = 1;
        aq_head++;
    }
    else {
        for (unsigned int i = 0; i < length; i++) {
            audio_buffer[2048 + i] = src[i];
        }
        sb16_hw_play(rate, length);
    }
}
void play(unsigned int sample, unsigned int length) {
    if (sb16_ready == 0 || length == 0 || length > 30720) {
        return;
    }
    if (hda_ready == 1) {
        hda_hw_play(sample, length);
        return;
    }
    if (smp_ap_running == 1) {
        sb16_enqueue_pcm(audio_buffer + 2048, length, sample);
    }
    else {
        sb16_hw_play(sample, length);
    }
}