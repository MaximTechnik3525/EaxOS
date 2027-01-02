#include "../eaxos_api.h"
#include "doomgeneric.h"
#include "doomkeys.h"
#include <stddef.h>
#include <stdarg.h>
#include "i_sound.h"
#include "w_wad.h"
static eaxos_api_t* sys_api;
static unsigned int ticks_ms = 0;
static int doom_running = 1;
static unsigned int sfx_end_tick = 0;
typedef struct {
    const unsigned char* data;
    unsigned int len;
    unsigned int pos;
    unsigned int rate;
    int vol;
    int active;
} sfx_chan_t;
static sfx_chan_t sfx_ch[4];
static snddevice_t eaxos_devs[] = { SNDDEVICE_SB, SNDDEVICE_PCSPEAKER };
static boolean I_EaxOS_Init(boolean p) {
    (void)p;
    for (int i = 0; i < 4; i++) { sfx_ch[i].active = 0; }
    return true;
}
static void I_EaxOS_Shut(void) {
    for (int i = 0; i < 4; i++) { sfx_ch[i].active = 0; }
    if (sys_api) { sys_api->no_sound(); }
}
static int I_EaxOS_Lump(sfxinfo_t *sfx) {
    char name[16];
    extern int snprintf(char* s, size_t n, const char* f, ...);
    snprintf(name, 16, "ds%s", sfx->name);
    return W_CheckNumForName(name);
}
static void I_EaxOS_Upd(void) {}
static void I_EaxOS_Par(int c, int v, int s) {
    (void)s;
    if (c >= 0 && c < 4) { sfx_ch[c].vol = v; }
}
static boolean I_EaxOS_Play(int c) {
    if (c >= 0 && c < 4 && sfx_ch[c].active) { return true; }
    return false;
}
static int I_EaxOS_Start(sfxinfo_t *sfx, int ch, int vol, int sep) {
    (void)sep;
    if (!sys_api || !sfx || sfx->lumpnum < 0 || ch < 0 || ch >= 4) { return -1; }
    int len = W_LumpLength(sfx->lumpnum);
    const unsigned char* d = (const unsigned char*)W_CacheLumpNum(sfx->lumpnum, 1);
    if (!d || len <= 32) { return -1; }
    if (d[0] == 3 && d[1] == 0) {
        unsigned int rate = d[2] | (d[3] << 8);
        unsigned int dmx_len = d[4] | (d[5] << 8) | (d[6] << 16) | (d[7] << 24);
        if (dmx_len > (unsigned int)(len - 8)) { dmx_len = len - 8; }
        if (rate == 0) { rate = 11025; }
        if (dmx_len > 32) {
            sfx_ch[ch].data = d + 24;
            sfx_ch[ch].len = dmx_len - 32;
            sfx_ch[ch].pos = 0;
            sfx_ch[ch].rate = rate;
            sfx_ch[ch].vol = vol;
            sfx_ch[ch].active = 1;
        }
    }
    return ch;
}
sound_module_t eaxos_pcspeaker_module = {
    eaxos_devs, 2, I_EaxOS_Init, I_EaxOS_Shut, I_EaxOS_Lump,
    I_EaxOS_Upd, I_EaxOS_Par, I_EaxOS_Start, I_EaxOS_Upd, I_EaxOS_Play, NULL
};
static unsigned char* mus_data = 0;
static unsigned int mus_len = 0;
static unsigned int mus_start = 0;
static unsigned int mus_pos = 0;
static int mus_playing = 0;
static int mus_loop = 0;
static int mus_vol = 64;
static unsigned int mus_delay_ticks = 0;
static unsigned int mix_last_tick = 0;
static int mus_ch_note[16];
static int mus_ch_env[16];
static unsigned int mus_ch_phase[16];
static unsigned char mix_pcm[2048];
static const unsigned short midi_freq[128] = {
    8,9,9,10,10,11,12,12,13,14,15,15,16,17,18,19,21,22,23,25,26,28,29,31,
    33,35,37,39,41,44,46,49,52,55,58,62,65,69,73,78,82,87,93,98,104,110,117,123,
    131,139,147,156,165,175,185,196,208,220,233,247,262,277,294,311,330,349,370,392,415,440,466,494,
    523,554,587,622,659,698,740,784,831,880,932,988,1047,1109,1175,1245,1319,1397,1480,1568,1661,1760,1865,1976,
    2093,2217,2349,2489,2637,2794,2960,3136,3322,3520,3729,3951,4186,4435,4699,4978,5274,5588,5920,6272,6645,7040,7459,7902,
    8372,8870,9397,9956,10548,11175,11840,12544
};
static boolean I_Mus_Init(void) {
    for (int i = 0; i < 16; i++) { mus_ch_note[i] = -1; mus_ch_env[i] = 0; mus_ch_phase[i] = 0; }
    return true;
}
static void I_Mus_Shut(void) { mus_playing = 0; }
static void I_Mus_Vol(int v) { mus_vol = v; }
static void I_Mus_Pause(void) { mus_playing = 0; }
static void I_Mus_Resume(void) { mus_playing = 1; }
static void* I_Mus_Reg(void* data, int len) {
    unsigned char* p = (unsigned char*)data;
    if (!p || len < 16 || p[0] != 'M' || p[1] != 'U' || p[2] != 'S' || p[3] != 0x1A) { return NULL; }
    mus_data = p;
    mus_len = (unsigned int)len;
    mus_start = p[6] | (p[7] << 8);
    mus_pos = mus_start;
    for (int i = 0; i < 16; i++) { mus_ch_note[i] = -1; mus_ch_env[i] = 0; }
    return data;
}
static void I_Mus_Unreg(void* h) { (void)h; mus_playing = 0; mus_data = 0; }
static void I_Mus_Play(void* h, boolean looping) {
    if (!h) { return; }
    mus_pos = mus_start;
    mus_loop = looping ? 1 : 0;
    mus_delay_ticks = 0;
    mix_last_tick = ticks_ms;
    for (int i = 0; i < 16; i++) { mus_ch_note[i] = -1; mus_ch_env[i] = 0; }
    mus_playing = 1;
}
static void I_Mus_Stop(void) { mus_playing = 0; }
static boolean I_Mus_IsPlaying(void) { return mus_playing ? true : false; }
static void I_Mus_Poll(void) {
    if (!sys_api || !sys_api->play_pcm) { return; }
    unsigned int elapsed = ticks_ms - mix_last_tick;
    if (elapsed < 70) { return; }
    if (elapsed > 140) { elapsed = 100; }
    mix_last_tick = ticks_ms;
    unsigned int rate = 11025;
    unsigned int samples = (rate * elapsed) / 1000;
    if (samples > 1600) { samples = 1600; }
    int has_sfx = 0;
    for (int c = 0; c < 4; c++) { if (sfx_ch[c].active) { has_sfx = 1; } }
    if (!mus_playing && !has_sfx) { return; }
    for (unsigned int i = 0; i < samples; i++) { mix_pcm[i] = 128; }
    if (mus_playing && mus_data && mus_vol > 0) {
        unsigned int out_i = 0;
        while (out_i < samples) {
            if (mus_delay_ticks == 0) {
                while (mus_pos < mus_len) {
                    unsigned char ev = mus_data[mus_pos++];
                    unsigned char ch = ev & 0x0F;
                    unsigned char type = (ev >> 4) & 0x07;
                    unsigned char last = (ev >> 7) & 1;
                    if (type == 0) {
                        if (mus_pos < mus_len) { mus_pos++; }
                        mus_ch_note[ch] = -1;
                        mus_ch_env[ch] = 0;
                    }
                    else if (type == 1) {
                        if (mus_pos < mus_len) {
                            unsigned char nb = mus_data[mus_pos++];
                            if (nb & 0x80) { if (mus_pos < mus_len) { mus_pos++; } }
                            if (ch != 15) {
                                mus_ch_note[ch] = nb & 0x7F;
                                mus_ch_env[ch] = 42;
                            }
                        }
                    }
                    else if (type == 2 || type == 3) {
                        if (mus_pos < mus_len) { mus_pos++; }
                    }
                    else if (type == 4) {
                        if (mus_pos + 1 < mus_len) { mus_pos += 2; }
                    }
                    else if (type == 6) {
                        if (mus_loop) {
                            mus_pos = mus_start;
                            for (int i = 0; i < 16; i++) { mus_ch_note[i] = -1; mus_ch_env[i] = 0; }
                        }
                        else { mus_playing = 0; }
                        break;
                    }
                    if (last) {
                        unsigned int d = 0;
                        while (mus_pos < mus_len) {
                            unsigned char b = mus_data[mus_pos++];
                            d = (d << 7) | (b & 0x7F);
                            if ((b & 0x80) == 0) { break; }
                        }
                        mus_delay_ticks = d;
                        break;
                    }
                }
                if (mus_pos >= mus_len) {
                    if (mus_loop) { mus_pos = mus_start; }
                    else { mus_playing = 0; }
                }
                if (!mus_playing) { break; }
            }
            unsigned int chunk = (mus_delay_ticks > 0) ? ((mus_delay_ticks * rate) / 140) : 78;
            if (chunk == 0) { chunk = 78; }
            if (out_i + chunk > samples) {
                unsigned int used_ticks = ((samples - out_i) * 140) / rate;
                if (used_ticks == 0 && mus_delay_ticks > 0) { used_ticks = 1; }
                if (mus_delay_ticks >= used_ticks) { mus_delay_ticks -= used_ticks; }
                else { mus_delay_ticks = 0; }
                chunk = samples - out_i;
            }
            else {
                mus_delay_ticks = 0;
            }
            for (unsigned int k = 0; k < chunk && out_i < samples; k++, out_i++) {
                int mix = 0;
                for (int c = 0; c < 15; c++) {
                    int n = mus_ch_note[c];
                    if (n >= 24 && n < 108 && mus_ch_env[c] > 0) {
                        unsigned int f = midi_freq[n];
                        mus_ch_phase[c] += f;
                        unsigned int p = mus_ch_phase[c] % rate;
                        int env = mus_ch_env[c];
                        int saw = (int)((p * (unsigned int)(env * 2)) / rate) - env;
                        mix += saw;
                        if ((out_i & 127) == 0 && mus_ch_env[c] > 12) { mus_ch_env[c]--; }
                    }
                }
                mix = (mix * mus_vol) / 80;
                int val = (int)mix_pcm[out_i] + mix;
                if (val < 0) { val = 0; }
                if (val > 255) { val = 255; }
                mix_pcm[out_i] = (unsigned char)val;
            }
        }
    }
    for (int c = 0; c < 4; c++) {
        if (!sfx_ch[c].active) { continue; }
        for (unsigned int i = 0; i < samples; i++) {
            unsigned int s_idx = sfx_ch[c].pos + (i * sfx_ch[c].rate) / rate;
            if (s_idx >= sfx_ch[c].len) {
                sfx_ch[c].active = 0;
                break;
            }
            int s = ((int)sfx_ch[c].data[s_idx] - 128);
            s = (s * sfx_ch[c].vol) / 127;
            int val = (int)mix_pcm[i] + s;
            if (val < 0) { val = 0; }
            if (val > 255) { val = 255; }
            mix_pcm[i] = (unsigned char)val;
        }
        if (sfx_ch[c].active) {
            sfx_ch[c].pos += (samples * sfx_ch[c].rate) / rate;
            if (sfx_ch[c].pos >= sfx_ch[c].len) { sfx_ch[c].active = 0; }
        }
    }
    sys_api->play_pcm(mix_pcm, samples, rate);
}
static snddevice_t eaxos_mus_devs[] = { SNDDEVICE_SB, SNDDEVICE_ADLIB, SNDDEVICE_GENMIDI };
music_module_t eaxos_music_module = {
    eaxos_mus_devs, 3, I_Mus_Init, I_Mus_Shut, I_Mus_Vol,
    I_Mus_Pause, I_Mus_Resume, I_Mus_Reg, I_Mus_Unreg, I_Mus_Play,
    I_Mus_Stop, I_Mus_IsPlaying, I_Mus_Poll
};
void DG_Init() {
    ticks_ms = 0;
    doom_running = 1;
}
void DG_DrawFrame() {
    if (!DG_ScreenBuffer || !sys_api) { return; }
    int offset_y = 40;
    for (int y = 0; y < DOOMGENERIC_RESY; y++) {
        int dst_y1 = offset_y + (y * 17) / 10;
        int dst_y2 = offset_y + ((y + 1) * 17) / 10;
        if (dst_y2 > sys_api->screen_h) { dst_y2 = sys_api->screen_h; }
        for (int x = 0; x < DOOMGENERIC_RESX; x++) {
            unsigned int pixel = DG_ScreenBuffer[y * DOOMGENERIC_RESX + x];
            unsigned short r = ((pixel >> 16) & 0xFF) >> 3;
            unsigned short g = ((pixel >> 8) & 0xFF) >> 2;
            unsigned short b = (pixel & 0xFF) >> 3;
            unsigned short rgb565 = (r << 11) | (g << 5) | b;
            int dst_x = x * 2;
            for (int dy = dst_y1; dy < dst_y2; dy++) {
                sys_api->back_buffer[dy * sys_api->screen_w + dst_x] = rgb565;
                sys_api->back_buffer[dy * sys_api->screen_w + dst_x + 1] = rgb565;
            }
        }
    }
    sys_api->update_screen();
    sys_api->sleep(8);
    ticks_ms += 16;
}
void DG_SleepMs(uint32_t ms) {
    sys_api->sleep(ms);
    ticks_ms += ms;
}
uint32_t DG_GetTicksMs() {
    return ticks_ms;
}
static unsigned char scancode_to_doom(unsigned char sc) {
    switch (sc) {
        case 0x1C: return KEY_ENTER;
        case 0x01: return KEY_ESCAPE;
        case 0x4B: case 0x1E: return KEY_LEFTARROW;
        case 0x4D: case 0x20: return KEY_RIGHTARROW;
        case 0x48: case 0x11: return KEY_UPARROW;
        case 0x50: case 0x1F: return KEY_DOWNARROW;
        case 0x1D: return KEY_FIRE;
        case 0x39: return KEY_USE;
        case 0x2A: case 0x36: return KEY_RSHIFT;
        case 0x0F: return KEY_TAB;
        case 0x15: return 'y';
        case 0x31: return 'n';
        case 0x02: return '1';
        case 0x03: return '2';
        case 0x04: return '3';
        case 0x05: return '4';
        case 0x06: return '5';
        case 0x07: return '6';
        case 0x08: return '7';

        default: return 0;
    }
}
// static unsigned char sfx_buf[4096];
// static void play_doom_shot() {
//     if (!sys_api || !sys_api->play_pcm) { return; }
//     unsigned int rate = 11025;
//     unsigned int len = 1800;
//     unsigned rng = 0x12345678;
//     unsigned int phase = 0;
//     for (unsigned int i = 0; i < len; i++) {
//         rng = rng * 1103515245 + 12345;
//         int noise = ((int)((rng >> 16) & 0xFF)) - 128;
//         unsigned int freq = 550 - (i * 480) / len;
//         phase += freq;
//         int punch = ((phase % rate) < (rate / 2)) ? 60 : -60;
//         int env = 100 - (int)((i * 95) / len);
//         int val = 128 + (((noise + punch) * env) >> 7);
//         if (val < 0) { val = 0; }
//         if (val > 255) { val = 255; }
//         sfx_buf[i] = (unsigned char)val;
//     }
//     sys_api->play_pcm(sfx_buf, len, rate);
// }
// static void play_doom_door() {
//     if (!sys_api || !sys_api->play_pcm) { return; }
//     unsigned int rate = 11025;
//     unsigned int len = 2800;
//     unsigned int phase1 = 0;
//     unsigned int phase2 = 0;
//     for (unsigned int i = 0; i < len; i++) {
//         unsigned int freq = 95 + (i * 35) / len;
//         phase1 += freq;
//         phase2 += freq * 3;
//         int w1 = ((phase1 % rate) < (rate / 2)) ? 32 : -32;
//         int w2 = ((phase2 % rate) < (rate / 2)) ? 14 : -14;
//         int clunk = (i < 350 || i > 3450) ? (((i % 40) < 20) ? 25 : -25) : 0;
//         int val = 128 + w1 + w2 + clunk;
//         if (val < 0) { val = 0; }
//         if (val > 255) { val = 255; }
//         sfx_buf[i] = (unsigned char)val;
//     }
//     sys_api->play_pcm(sfx_buf, len, rate);
// }
static int ctrl_held = 0;
static int space_held = 0;
#include "d_event.h"
static unsigned char mouse_pkt[3];
static int mouse_idx = 0;
int DG_GetKey(int* pressed, unsigned char* doomKey) {
    while (1) {
        unsigned char status = sys_api->inb(0x64);
        if ((status & 0x01) == 0) {
            return 0;
        }
        unsigned char data = sys_api->inb(0x60);
        if (status & 0x20) {
            if (mouse_idx == 0 && (data & 0x08) == 0) {
                continue;
            }
            mouse_pkt[mouse_idx++] = data;
            if (mouse_idx == 3) {
                mouse_idx = 0;
                unsigned char p0 = mouse_pkt[0];
                if (p0 & 0xC0) {
                    continue;
                }
                int dx = mouse_pkt[1];
                int dy = mouse_pkt[2];
                if (p0 & 0x10) { dx |= 0xFFFFFF00; }
                if (p0 & 0x20) { dy |= 0xFFFFFF00; }
                static int prev_lmb = 0;
                int lmb = p0 & 0x01;
                prev_lmb = lmb;
                event_t ev;
                ev.type = ev_mouse;
                ev.data1 = p0 & 0x07;
                ev.data2 = dx * 4;
                ev.data3 = 0;
                D_PostEvent(&ev);
            }
        } else {
            if (data == 0x58) {
                doom_running = 0;
                return 0;
            }
            int is_pressed = (data < 0x80) ? 1 : 0;
            unsigned char dk = scancode_to_doom(data & 0x7F);
            if (dk != 0) {
                *pressed = is_pressed;
                *doomKey = dk;
                return 1;
            }
        }
    }
}
void DG_SetWindowTitle(const char* title) { (void)title; }
static unsigned char* heap_ptr = (unsigned char*)0x4000000;
void* malloc(size_t size) {
    size = (size + 15) & ~15;
    void* p = heap_ptr;
    heap_ptr += size;
    return p;
}
void free(void* ptr) { (void)ptr; }
void* calloc(size_t nmemb, size_t size) {
    size_t total = nmemb * size;
    unsigned char* p = (unsigned char*)malloc(total);
    for (size_t i  = 0; i < total; i++) {
        p[i] = 0;
    }
    return p;
}
void* realloc(void* ptr, size_t size) {
    void* new_p = malloc(size);
    if (ptr && new_p) {
        unsigned char* s = (unsigned char*)ptr;
        unsigned char* d = (unsigned char*)new_p;
        for (size_t i = 0; i < size; i++) {
            d[i] = s[i];
        }
    }
    return new_p;
}
typedef struct {
    unsigned char* data;
    unsigned int size;
    unsigned int pos;
    int in_use;
} MEM_FILE;
static MEM_FILE wad_file;
FILE* fopen(const char* filename, const char* mode) {
    (void)mode;
    if (!sys_api || !sys_api->wad_addr) {
        return NULL;
    }
    const char* p = filename;
    int is_wad = 0;
    while (*p) {
        if ((*p == 'w' || *p == 'W') && (*(p+1) == 'a' || *(p+1) == 'A') && (*(p+2) == 'd' || *(p+2) == 'D')) {
            is_wad = 1;
            break;
        }
        p++;
    }
    if (!is_wad) { return NULL; }
    wad_file.data = sys_api->wad_addr;
    wad_file.size = sys_api->wad_size;
    wad_file.pos = 0;
    wad_file.in_use = 1;
    return (FILE*)&wad_file;
}

int fclose(FILE* stream) {
    if (stream == (FILE*)&wad_file) {
        wad_file.in_use = 0;
    }
    return 0;
}

size_t fread(void* ptr, size_t size, size_t nmemb, FILE* stream) {
    if (stream != (FILE*)&wad_file || !wad_file.in_use) {
        return 0;
    }
    size_t total = size * nmemb;
    if (wad_file.pos + total > wad_file.size) {
        total = wad_file.size - wad_file.pos;
    }
    unsigned char* dst = (unsigned char*)ptr;
    for (size_t i = 0; i < total; i++) {
        dst[i] = wad_file.data[wad_file.pos + i];
    }
    wad_file.pos += total;
    return total / size;
}

size_t fwrite(const void* ptr, size_t size, size_t nmemb, FILE* stream) {
    (void)ptr; (void)size; (void)nmemb; (void)stream;
    return 0;
}

int fseek(FILE* stream, long offset, int whence) {
    if (stream != (FILE*)&wad_file || !wad_file.in_use) {
        return -1;
    }
    long new_pos = 0;
    if (whence == 0) {
        new_pos = offset;
    }
    else if (whence == 1) {
        new_pos = (long)wad_file.pos + offset;
    }
    else if (whence == 2) {
        new_pos = (long)wad_file.size + offset;
    }
    if (new_pos < 0) {
        new_pos = 0;
    }
    if ((unsigned int)new_pos > wad_file.size) {
        new_pos = wad_file.size;
    }
    wad_file.pos = (unsigned int)new_pos;
    return 0;
}

long ftell(FILE* stream) {
    if (stream != (FILE*)&wad_file || !wad_file.in_use) {
        return -1;
    }
    return (long)wad_file.pos;
}

int fflush(FILE* stream) { (void)stream; return 0; }
int remove(const char* path) { (void)path; return 0; }
int rename(const char* oldp, const char* newp) { (void)oldp; (void)newp; return 0; }
int mkdir(const char* path, unsigned int mode) { (void)path; (void)mode; return 0; }
int printf(const char* fmt, ...) { (void)fmt; return 0; }
int puts(const char* s) { (void)s; return 0; }
int putchar(int c) { return c; }
void exit(int status) { (void)status; doom_running = 0; while (1); }
static int err_y = 80;

int fprintf(FILE* stream, const char* fmt, ...) {
    (void)stream;
    if (sys_api && fmt) {
        sys_api->print_string((char*)fmt, 20, err_y, 0xF800);
        err_y += 16;
        sys_api->update_screen();
    }
    return 0;
}

extern int vsnprintf(char* str, size_t size, const char* format, va_list ap);
int vfprintf(FILE* stream, const char* fmt, va_list ap) {
    (void)stream;
    if (sys_api && fmt) {
        char buf[256];
        vsnprintf(buf, sizeof(buf), fmt, ap);
        sys_api->print_string(buf, 20, err_y, 0xF800);
        err_y += 16;
        sys_api->update_screen();
    }
    return 0;
}

void _start(eaxos_api_t* api) {
    sys_api = api;
    heap_ptr = (unsigned char*)0x4000000;
    for (int y = 0; y < 40; y++) {
        for (int x = 0; x < sys_api->screen_w; x++) {
            sys_api->back_buffer[y * sys_api->screen_w + x] = 0x10A2;
        }
    }
    api->print_string("Loading DOOM (Shareware)...", 11, 11, 0x0000);
    api->print_string("Loading DOOM (Shareware)...", 10, 10, 0xF800);
    api->print_string("Controls: [WASD/ARROWS/MOUSE] - Move, [CTRL/LMB] - Fire, [SPACE] - Use, [1-7] - Change weapon, [TAB] - Map, [Shift] - Sprint, [F12] - Exit to EaxOS.", 11, 24, 0x0000);
    api->print_string("Controls: [WASD/ARROWS/MOUSE] - Move, [CTRL/LMB] - Fire, [SPACE] - Use, [1-7] - Change weapon, [TAB] - Map, [Shift] - Sprint, [F12] - Exit to EaxOS.", 10, 23, 0x07FF);
    api->update_screen();
        char dbg[64];
    extern int snprintf(char* str, size_t size, const char* format, ...);
    if (api->wad_addr && api->wad_size > 12) {
        snprintf(dbg, sizeof(dbg), "WAD Header: %c%c%c%c | Size: %d bytes",
                 api->wad_addr[0], api->wad_addr[1], api->wad_addr[2], api->wad_addr[3], api->wad_size);
        api->print_string(dbg, 20, 60, 0x07E0);
    } else {
        api->print_string("ERROR: WAD NOT LOADED BY GRUB!", 20, 60, 0xF800);
    }
    api->update_screen();
    char* argv[] = {"doom", "-iwad", "doom1.wad", "-sfxvolume", "15", "-musicvolume", "6"};
    doomgeneric_Create(7, argv);
    while (doom_running) {
        doomgeneric_Tick();
    }
}