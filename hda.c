unsigned int pci_read_config(unsigned char bus, unsigned char slot, unsigned char func, unsigned char offset);
void pci_write_config(unsigned char bus, unsigned char slot, unsigned char func, unsigned char offset, unsigned int value);
void map_mmio_region(unsigned int phys_addr);
void serial_print(char* str);
void sleep(unsigned int ms);
extern unsigned char audio_buffer[32768];
int hda_ready = 0;
static volatile unsigned char* hda_mmio = 0;
static unsigned int hda_sd = 0;
typedef struct {
    unsigned long long addr;
    unsigned int len;
    unsigned int ioc;
} __attribute__((packed)) hda_bdl_t;
static hda_bdl_t hda_bdl[2] __attribute__((aligned(128)));
#define HDA_RING_FRAMES 131072
#define HDA_RING_BYTES (HDA_RING_FRAMES * 4)
extern volatile unsigned int pit_ticks_ms;
static unsigned int hda_clear_ms = 0;
static short hda_ring[HDA_RING_FRAMES * 2] __attribute__((aligned(128)));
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
    if (hda_ready == 1 && hda_clear_ms != 0 && pit_ticks_ms >= hda_clear_ms) {
        hda_clear_ms = 0;
        for (unsigned int i = 0; i < HDA_RING_FRAMES * 2; i++) { hda_ring[i] = 0; }
        for (unsigned int off = 0; off < HDA_RING_BYTES; off += 64) {
            __asm__ __volatile__("clflush (%0)" :: "r"((unsigned char*)hda_ring + off) : "memory");
        }
        __asm__ __volatile__("mfence" ::: "memory");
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
static void hda_start_ring() {
    for (unsigned int i = 0; i < HDA_RING_FRAMES * 2; i++) { hda_ring[i] = 0; }
    unsigned int half_bytes = HDA_RING_BYTES / 2;
    hda_bdl[0].addr = (unsigned long long)(unsigned int)hda_ring;
    hda_bdl[0].len = half_bytes;
    hda_bdl[0].ioc = 0;
    hda_bdl[1].addr = (unsigned long long)((unsigned int)hda_ring + half_bytes);
    hda_bdl[1].len = half_bytes;
    hda_bdl[1].ioc = 0;
    hda_sd = 0x80 + (((hda_r16(0x00) >> 8) & 0x0F) * 0x20);
    hda_w8(hda_sd + 0x00, 0x00);
    int t = 10000;
    while ((hda_r8(hda_sd + 0x00) & 2) && t--) { __asm__ __volatile__("pause"); }
    hda_w8(hda_sd + 0x00, 0x01);
    t = 10000;
    while (((hda_r8(hda_sd + 0x00) & 1) == 0) && t--) { __asm__ __volatile__("pause"); }
    hda_w8(hda_sd + 0x00, 0x00);
    t = 10000;
    while ((hda_r8(hda_sd + 0x00) & 1) && t--) { __asm__ __volatile__("pause"); }
    hda_w8(hda_sd + 0x03, 0x1C);
    hda_w32(hda_sd + 0x08, HDA_RING_BYTES);
    hda_w16(hda_sd + 0x0C, 1);
    hda_w16(hda_sd + 0x12, 0x0011);
    hda_w32(hda_sd + 0x18, (unsigned int)hda_bdl);
    hda_w32(hda_sd + 0x1C, 0);
    hda_w8(hda_sd + 0x02, 0x10);
    __asm__ __volatile__("pause");
    hda_w8(hda_sd + 0x00, 0x02);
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
            hda_start_ring();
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
    unsigned int lpib = hda_r32(hda_sd + 0x04);
    unsigned int cur_frame = (lpib / 4) & (HDA_RING_FRAMES - 1);
    unsigned int start_frame = (cur_frame + 480) & (HDA_RING_FRAMES - 1);
    unsigned int frames = (len * 48000) / rate;
    if (frames > HDA_RING_FRAMES - 2048) { frames = HDA_RING_FRAMES - 2048; }
    if (frames < 16) { frames = 16; }
    unsigned char* src = audio_buffer + 2048;
    for (unsigned int i = 0; i < frames; i++) {
        unsigned int idx = (i * rate) / 48000;
        if (idx >= len) { idx = len - 1; }
        short s16 = (short)(((int)src[idx] - 128) << 7);
        unsigned int f_idx = (start_frame + i) & (HDA_RING_FRAMES - 1);
        hda_ring[f_idx * 2] = s16;
        hda_ring[f_idx * 2 + 1] = s16;
    }
    unsigned int clear_cnt = HDA_RING_FRAMES - frames - 480;
    for (unsigned int i = 0; i < clear_cnt; i++) {
        unsigned int f_idx = (start_frame + frames + i) & (HDA_RING_FRAMES - 1);
        hda_ring[f_idx * 2] = 0;
        hda_ring[f_idx * 2 + 1] = 0;
    }
    for (unsigned int off = 0; off < HDA_RING_BYTES; off += 64) {
        __asm__ __volatile__("clflush (%0)" :: "r"((unsigned char*)hda_ring + off) : "memory");
    }
    __asm__ __volatile__("mfence" ::: "memory");
    hda_clear_ms = pit_ticks_ms + (len * 1000) / rate + 40;
}