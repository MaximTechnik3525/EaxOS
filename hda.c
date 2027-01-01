unsigned int pci_read_config(unsigned char bus, unsigned char slot, unsigned char func, unsigned char offset);
void pci_write_config(unsigned char bus, unsigned char slot, unsigned char func, unsigned char offset, unsigned int value);
void map_mmio_region(unsigned int phys_addr);
void serial_print(char* str);
void sleep(unsigned int ms);
extern unsigned char audio_buffer[32768];
extern volatile unsigned int pit_ticks_ms;
static unsigned int hda_stop_ms = 0;
static unsigned int hda_sd = 0;
static volatile int hda_lock = 0;
int hda_ready = 0;
static volatile unsigned char* hda_mmio = 0;
typedef struct {
    unsigned long long addr;
    unsigned int len;
    unsigned int ioc;
} __attribute__((packed)) hda_bdl_t;
static hda_bdl_t hda_bdl[2] __attribute__((aligned(128)));
static short hda_buf[131072] __attribute__((aligned(128)));
static short hda_zero[1024] __attribute__((aligned(128)));
static inline unsigned int hda_r32(unsigned int r) { return *(volatile unsigned int*)(hda_mmio + r); }
static inline void hda_w32(unsigned int r, unsigned int v) { *(volatile unsigned int*)(hda_mmio + r) = v; }
static inline unsigned short hda_r16(unsigned int r) { return *(volatile unsigned short*)(hda_mmio + r); }
static inline void hda_w16(unsigned int r, unsigned short v) { *(volatile unsigned short*)(hda_mmio + r) = v; }
static inline unsigned char hda_r8(unsigned int r) { return *(volatile unsigned char*)(hda_mmio + r); }
static inline void hda_w8(unsigned int r, unsigned char v) { *(volatile unsigned char*)(hda_mmio + r) = v; }
static unsigned int hda_verb(unsigned int cad, unsigned int nid, unsigned int v) {
    unsigned int cmd = ((cad & 0x0F) << 28) | ((nid & 0xFF) << 20) | (v & 0xFFFFF);
    int t = 10000;
    while ((hda_r16(0x68) & 1) && t--) { __asm__ __volatile__("pause"); }
    hda_w16(0x68, 2);
    hda_w32(0x60, cmd);
    hda_w16(0x68, 1);
    t = 20000;
    while (t--) {
        unsigned short irs = hda_r16(0x68);
        if ((irs & 1) == 0 && (irs & 2) != 0) {
            unsigned int res = hda_r32(0x64);
            hda_w16(0x68, 2);
            return res;
        }
        __asm__ __volatile__("pause");
    }
    return 0xFFFFFFFF;
}
void hda_tick() {
    if (hda_ready == 1 && hda_stop_ms != 0 && pit_ticks_ms >= hda_stop_ms) {
        if (__sync_lock_test_and_set(&hda_lock, 1)) { return; }
        if (hda_stop_ms != 0 && pit_ticks_ms >= hda_stop_ms) {
            hda_w8(hda_sd + 0x00, 0x00);
            int t = 10000;
            while ((hda_r8(hda_sd + 0x00) & 2) && t--) { __asm__ __volatile__("pause"); }
            hda_w8(hda_sd + 0x03, 0x1C);
            hda_stop_ms = 0;
        }
        __sync_lock_release(&hda_lock);
    }
}
static void hda_codec(unsigned int cad) {
    unsigned int sub = hda_verb(cad, 0, 0xF0004);
    if (sub == 0xFFFFFFFF) { return; }
    unsigned int s_nid = (sub >> 16) & 0xFF;
    unsigned int n_nid = sub & 0xFF;
    for (unsigned int afg = s_nid; afg < s_nid + n_nid; afg++) {
        if ((hda_verb(cad, afg, 0xF0005) & 0xFF) != 1) { continue; }
        hda_verb(cad, afg, 0x7FF00);
        sleep(20);
        hda_verb(cad, afg, 0x70500);
        sleep(10);
        hda_verb(cad, afg, 0x70500);
        sleep(10);
        unsigned int wi = hda_verb(cad, afg, 0xF0004);
        unsigned int ws = (wi >> 16) & 0xFF;
        unsigned int wc = wi & 0xFF;
        for (unsigned int nid = ws; nid < ws + wc; nid++) {
            unsigned int wt = (hda_verb(cad, nid, 0xF0009) >> 20) & 0x0F;
            hda_verb(cad, nid, 0x70500);
            if (wt == 0) {
                hda_verb(cad, nid, 0x70610);
                hda_verb(cad, nid, 0x20011);
                hda_verb(cad, nid, 0x3B07F);
            }
            else if (wt == 2 || wt == 3) {
                hda_verb(cad, nid, 0x70100);
                hda_verb(cad, nid, 0x3B07F);
                for (unsigned int i = 0; i < 8; i++) { hda_verb(cad, nid, 0x37000 | (i << 8) | 0x7F); }
            }
            else if (wt == 4) {
                if (hda_verb(cad, nid, 0xF000C) & 0x10) {
                    hda_verb(cad, nid, 0x70100);
                    hda_verb(cad, nid, 0x707C4);
                    hda_verb(cad, nid, 0x70C02);
                    hda_verb(cad, nid, 0x3B07F);
                    hda_verb(cad, nid, 0x3707F);
                }
            }
        }
        return;
    }
}
static int hda_try_dev(int b, int s, int f) {
    unsigned int bar0 = pci_read_config(b, s, f, 0x10);
    unsigned int bar1 = pci_read_config(b, s, f, 0x14);
    unsigned int mmio = bar0 & 0xFFFFFFF0;
    if ((bar0 & 0x04) && bar1 != 0) {
        pci_write_config(b, s, f, 0x04, pci_read_config(b, s, f, 0x04) & ~0x06);
        pci_write_config(b, s, f, 0x10, 0xD0000000);
        pci_write_config(b, s, f, 0x14, 0x00000000);
        mmio = 0xD0000000;
    }
    if (mmio == 0) { return 0; }
    pci_write_config(b, s, f, 0x04, pci_read_config(b, s, f, 0x04) | 0x06);
    map_mmio_region(mmio);
    hda_mmio = (volatile unsigned char*)mmio;
    if (hda_r32(0x00) == 0xFFFFFFFF) { return 0; }
    hda_w32(0x08, 0); sleep(10);
    hda_w32(0x08, 1); sleep(25);
    unsigned short st = hda_r16(0x0E);
    if (st == 0) { return 0; }
    for (unsigned int c = 0; c < 15; c++) {
        if (st & (1 << c)) {
            hda_codec(c);
            hda_ready = 1;
            serial_print("\nIntel HDA initialized!\n");
            return 1;
        }
    }
    return 0;
}
int init_hda() {
    hda_ready = 0;
    for (int pass = 0; pass < 2; pass++) {
        for (int b = 0; b < 8; b++) {
            for (int s = 0; s < 32; s++) {
                for (int f = 0; f < 8; f++) {
                    unsigned int id = pci_read_config(b, s, f, 0);
                    if ((id & 0xFFFF) == 0xFFFF) { if (f == 0) break; continue; }
                    unsigned int cl = pci_read_config(b, s, f, 0x08);
                    if (((cl >> 24) & 0xFF) == 0x04 && ((cl >> 16) & 0xFF) == 0x03) {
                        unsigned short ven = id & 0xFFFF;
                        if (pass == 0 && (ven == 0x10DE || ven == 0x1002)) { continue; }
                        if (hda_try_dev(b, s, f)) { return 1; }
                    }
                }
            }
        }
    }
    return 0;
}
void hda_hw_play(unsigned int rate, unsigned int len) {
    if (hda_ready == 0 || len == 0 || len > 30720) { return; }
    if (rate == 0) { rate = 11025; }
    while (__sync_lock_test_and_set(&hda_lock, 1)) { __asm__ __volatile__("pause"); }
    unsigned int sd = 0x80 + (((hda_r16(0x00) >> 8) & 0x0F) * 0x20);
    hda_w8(sd, 0);
    int t = 10000;
    while ((hda_r8(sd) & 2) && t--) { __asm__ __volatile__("pause"); }
    unsigned int frames = (len * 48000) / rate;
    if (frames > 65530) { frames = 65530; }
    if (frames < 16) { frames = 16; }
    unsigned char* src = audio_buffer + 2048;
    for (unsigned int i = 0; i < frames; i++) {
        unsigned int idx = (i * rate) / 48000;
        if (idx >= len) { idx = len - 1; }
        short s16 = (short)(((int)src[idx] - 128) << 7);
        hda_buf[i * 2] = s16;
        hda_buf[i * 2 + 1] = s16;
    }
    unsigned int blen = frames * 4;
    hda_bdl[0].addr = (unsigned long long)(unsigned int)hda_buf;
    hda_bdl[0].len = blen;
    hda_bdl[0].ioc = 0;
    hda_bdl[1].addr = (unsigned long long)(unsigned int)hda_zero;
    hda_bdl[1].len = 2048;
    hda_bdl[1].ioc = 0;
    hda_w8(sd + 0x03, 0x1C);
    hda_w32(sd + 0x18, 0);
    hda_w32(sd + 0x1C, 0);
    hda_w8(sd, 1);
    t = 10000;
    while (((hda_r8(sd) & 1) == 0) && t--) { __asm__ __volatile__("pause"); }
    hda_w8(sd, 0);
    t = 10000;
    while ((hda_r8(sd) & 1) && t--) { __asm__ __volatile__("pause"); }
    hda_w8(sd + 0x03, 0x1C);
    hda_w32(sd + 0x08, blen + 2048);
    hda_w16(sd + 0x0C, 1);
    hda_w16(sd + 0x12, 0x0011);
    hda_w32(sd + 0x18, (unsigned int)hda_bdl);
    hda_w32(sd + 0x1C, 0);
    hda_w8(sd + 0x02, 0x10);
    __asm__ __volatile__("pause");
    hda_w8(sd + 0x00, 0x02);
    hda_sd = sd;
    hda_stop_ms = pit_ticks_ms + (len * 1000) / rate + 15;
    __sync_lock_release(&hda_lock);
}