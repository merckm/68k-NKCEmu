/*
 * System test of the interrupts with a small 68000 program:
 *  - default: the program sets the FPGA timer to 1 ms and counts the level 5 interrupts
 *    (autovector 29). The timer runs with the host real time, so after about 100 ms there
 *    must be about 100 interrupts, independent of the CPU emulation speed.
 *  - "nmi": 68008 with the VSYNC interrupt on NMI (INT + NMI switches): one NMI per frame
 *    (20 ms), i.e. about 5 in 100 ms.
 */
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include "m68k.h"
#include "config.h"

extern config g_config;
extern bool g_cpu68000;
extern unsigned char g_ram[];
extern struct timeval oldtime, oldtime2, akttime;
void init_windows(bool windowed);

static const unsigned char program[] = {
    0x13, 0xFC, 0x00, 0x04, 0x00, 0xFF, 0xFF, 0xE8,   /* move.b #$04,$FFFFE8  CTRL: write mode 10 */
    0x13, 0xFC, 0x00, 0x03, 0x00, 0xFF, 0xFF, 0xEA,   /* move.b #$03,$FFFFEA  high byte          */
    0x13, 0xFC, 0x00, 0xE7, 0x00, 0xFF, 0xFF, 0xEC,   /* move.b #$E7,$FFFFEC  low byte: 999       */
    0x13, 0xFC, 0x00, 0x81, 0x00, 0xFF, 0xFF, 0xE8,   /* move.b #$81,$FFFFE8  RUN + IE            */
    0x46, 0xFC, 0x20, 0x00,                           /* move.w #$2000,sr     enable interrupts   */
    0x60, 0xFE,                                       /* bra.s  *                                 */
};
static const unsigned char isr[] = {
    0x52, 0xB9, 0x00, 0x00, 0x06, 0x00,               /* addq.l #1,$600                           */
    0x13, 0xFC, 0x00, 0x81, 0x00, 0xFF, 0xFF, 0xE8,   /* move.b #$81,$FFFFE8  clear TOVF          */
    0x4E, 0x73,                                       /* rte                                      */
};

static void put_long(unsigned int a, unsigned int v)
{
    g_ram[a] = v >> 24; g_ram[a + 1] = v >> 16; g_ram[a + 2] = v >> 8; g_ram[a + 3] = v;
}

int main(int argc, char **argv)
{
    const bool nmi = argc > 1 && strcmp(argv[1], "nmi") == 0;
    setenv("SDL_VIDEODRIVER", "dummy", 0);
    g_config.gdp64XMag = 1;
    g_config.gdp64YMag = 1;
    g_config.cpuSpeed = 8;
    g_config.soundDriver = "none";
    init_windows(true);

    g_cpu68000 = !nmi;
    g_config.setINT = nmi;
    g_config.setNMI = nmi;
    memset(g_ram, 0, 0x1000);
    put_long(0x000, 0x00001000);         /* SSP */
    put_long(0x004, 0x00000400);         /* PC */
    put_long(0x074, 0x00000500);         /* level 5 autovector */
    put_long(0x07C, 0x00000500);         /* level 7 autovector (NMI) */
    memcpy(&g_ram[0x400], program, sizeof(program));
    memcpy(&g_ram[0x500], isr, sizeof(isr));
    if (nmi)
    {
        g_ram[0x400] = 0x46; g_ram[0x401] = 0xFC; g_ram[0x402] = 0x20; g_ram[0x403] = 0x00; /* move.w #$2000,sr */
        g_ram[0x404] = 0x60; g_ram[0x405] = 0xFE;                                         /* bra.s * */
        memset(&g_ram[0x506], 0x4E, 8);                                                   /* no timer access */
        for (int i = 0x507; i < 0x50E; i += 2) g_ram[i] = 0x71;                           /* nop */
    }

    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);
    m68k_pulse_reset();
    /* time stamps of the VSYNC / event handling, initialised like in main() */
    gettimeofday(&oldtime, NULL);
    gettimeofday(&oldtime2, NULL);
    gettimeofday(&akttime, NULL);

    struct timeval start, now;
    gettimeofday(&start, NULL);
    long elapsed_us = 0;
    while (elapsed_us < 100000)
    {
        m68k_execute(1000);
        gettimeofday(&now, NULL);
        elapsed_us = (now.tv_sec - start.tv_sec) * 1000000L + (now.tv_usec - start.tv_usec);
    }
    const unsigned int count = (g_ram[0x600] << 24) | (g_ram[0x601] << 16) | (g_ram[0x602] << 8) | g_ram[0x603];
    const long expected = elapsed_us / (nmi ? 20000 : 1000);
    printf("%u %s interrupts in %ld us (expected about %ld)\n", count, nmi ? "VSYNC NMI" : "timer", elapsed_us, expected);
    /* the first timer overflow occurs 1 ms after the start of the program; with a busy
       host some overflows may still be pending at the end of the measurement */
    /* the first VSYNC comes 20 ms after the start, the host may be busy */
    const bool ok = nmi ? (count + 2 >= (unsigned long)expected && count <= expected + 1)
                        : (count * 100 >= (unsigned long)expected * 85 && count <= expected + 1);
    printf("nkc_timer_irq_test: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
