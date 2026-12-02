/*
 * System test of the 6551 (SER) interrupt like the Tang Nano SoC (Ser1.vhd), 68000 mode,
 * level 5 autovector:
 *  - register level: reset value, status bit 7, soft reset
 *  - TX interrupt (command bits 4:2 = 001): the ISR sends 5 bytes, then switches the
 *    TX interrupt off
 *  - RX interrupt (command bit 1 = 0): 3 bytes sent to the UDP port 60001 are read by the ISR
 * The UDP parts are skipped if the ports are in use.
 */
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "m68k.h"
#include "config.h"
#include "ser.h"

extern config g_config;
extern bool g_cpu68000;
extern unsigned char g_ram[];
extern struct timeval oldtime, oldtime2, akttime;
extern bool socket_open;
void init_windows(bool windowed);

static int failures = 0;

#define CHECK_EQ(actual, expected)                                                        \
    do                                                                                    \
    {                                                                                     \
        unsigned long a_ = (unsigned long)(actual), e_ = (unsigned long)(expected);       \
        if (a_ != e_)                                                                     \
        {                                                                                 \
            printf("%s:%d: %s = 0x%lX, expected 0x%lX\n", __FILE__, __LINE__, #actual, a_, e_); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

/* control 0x1E (9600 baud), command 0x05 (TX IRQ, RX IRQ on), ($604) = $700, write 'A' */
static const unsigned char program[] = {
    0x13, 0xFC, 0x00, 0x1E, 0x00, 0xFF, 0xFF, 0xE6, 0x13, 0xFC, 0x00, 0x05,
    0x00, 0xFF, 0xFF, 0xE4, 0x23, 0xFC, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00,
    0x06, 0x04, 0x46, 0xFC, 0x20, 0x00, 0x13, 0xFC, 0x00, 0x41, 0x00, 0xFF,
    0xFF, 0xE0, 0x60, 0xFE,
};
/*
 isr: btst #3,$FFFFE2 / beq.s tx
      move.b $FFFFE0,d0 / move.l $604,a0 / move.b d0,(a0)+ / move.l a0,$604 / rte
 tx:  addq.l #1,$600 / cmpi.l #5,$600 / bcc.s stop / move.b #'B',$FFFFE0 / rte
 stop: move.b #$09,$FFFFE4 / rte                  (TX interrupt off)
 */
static const unsigned char isr[] = {
    0x08, 0x39, 0x00, 0x03, 0x00, 0xFF, 0xFF, 0xE2, 0x67, 0x16, 0x10, 0x39,
    0x00, 0xFF, 0xFF, 0xE0, 0x20, 0x79, 0x00, 0x00, 0x06, 0x04, 0x10, 0xC0,
    0x23, 0xC8, 0x00, 0x00, 0x06, 0x04, 0x4E, 0x73, 0x52, 0xB9, 0x00, 0x00,
    0x06, 0x00, 0x0C, 0xB9, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x06, 0x00,
    0x64, 0x0A, 0x13, 0xFC, 0x00, 0x42, 0x00, 0xFF, 0xFF, 0xE0, 0x4E, 0x73,
    0x13, 0xFC, 0x00, 0x09, 0x00, 0xFF, 0xFF, 0xE4, 0x4E, 0x73,
};

static void put_long(unsigned int a, unsigned int v)
{
    g_ram[a] = v >> 24; g_ram[a + 1] = v >> 16; g_ram[a + 2] = v >> 8; g_ram[a + 3] = v;
}

static unsigned int get_long(unsigned int a)
{
    return (g_ram[a] << 24) | (g_ram[a + 1] << 16) | (g_ram[a + 2] << 8) | g_ram[a + 3];
}

static void run_ms(int ms)
{
    struct timeval start, now;
    gettimeofday(&start, NULL);
    long us = 0;
    while (us < ms * 1000L)
    {
        m68k_execute(1000);
        gettimeofday(&now, NULL);
        us = (now.tv_sec - start.tv_sec) * 1000000L + (now.tv_usec - start.tv_usec);
    }
}

static void test_registers(void)
{
    ser_reset();
    CHECK_EQ(ser_pF2_in(), 0x02);               /* receiver interrupt disabled */
    CHECK_EQ(ser_irq(), false);
    CHECK_EQ(ser_pF1_in() & 0x90, 0x10);        /* TX empty, no IRQ */
    ser_pF2_out(0x05);                          /* TX interrupt on: set by the next byte */
    CHECK_EQ(ser_irq(), false);
    ser_pF0_out('x');
    CHECK_EQ(ser_irq(), true);
    CHECK_EQ(ser_pF1_in() & 0x80, 0x80);
    CHECK_EQ(ser_irq(), true);                  /* reading the status does not clear it */
    ser_pF2_out(0x09);                          /* TX interrupt off */
    CHECK_EQ(ser_irq(), false);
    ser_pF3_out(0x0E);                          /* no receiver clock: socket stays closed */
    ser_pF1_out(0x00);                          /* soft reset: control 4:0 cleared */
    CHECK_EQ(ser_pF3_in(), 0x00);
    CHECK_EQ(ser_pF2_in(), 0x09);               /* command unchanged */
    ser_pF3_out(0x00);
    ser_reset();
}

int main(void)
{
    setenv("SDL_VIDEODRIVER", "dummy", 0);
    g_config.gdp64XMag = 1;
    g_config.gdp64YMag = 1;
    g_config.cpuSpeed = 8;
    g_config.soundDriver = "none";
    init_windows(true);
    test_registers();

    /* receiver of the TX bytes (port 60002) */
    int rxs = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(60002);
    const bool txUdp = bind(rxs, (struct sockaddr *)&a, sizeof(a)) == 0;
    struct timeval tmo = {0, 200000};
    setsockopt(rxs, SOL_SOCKET, SO_RCVTIMEO, &tmo, sizeof(tmo));

    g_cpu68000 = true;
    memset(g_ram, 0, 0x1000);
    put_long(0x000, 0x00001000);
    put_long(0x004, 0x00000400);
    put_long(0x074, 0x00000500);                /* level 5 autovector */
    memcpy(&g_ram[0x400], program, sizeof(program));
    memcpy(&g_ram[0x500], isr, sizeof(isr));
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);
    m68k_pulse_reset();
    gettimeofday(&oldtime, NULL);
    gettimeofday(&oldtime2, NULL);
    gettimeofday(&akttime, NULL);

    /* TX interrupt: 5 interrupts, then switched off */
    run_ms(20);
    CHECK_EQ(get_long(0x600), 5);
    CHECK_EQ(ser_irq(), false);
    if (txUdp && socket_open)
    {
        char buf[16];
        int n = 0;
        for (int i = 0; i < 10 && n < 5; i++)
        {
            const ssize_t r = recv(rxs, buf + n, sizeof(buf) - n, 0);
            if (r > 0)
                n += (int)r;
        }
        CHECK_EQ(n, 5);
        CHECK_EQ(memcmp(buf, "ABBBB", 5), 0);
    }
    else
        printf("ser_irq_test: UDP TX check skipped (port in use)\n");

    /* RX interrupt: 3 bytes to port 60001 */
    if (socket_open)
    {
        int txs = socket(AF_INET, SOCK_DGRAM, 0);
        a.sin_port = htons(60001);
        sendto(txs, "xyz", 3, 0, (struct sockaddr *)&a, sizeof(a));
        close(txs);
        run_ms(20);
        CHECK_EQ(get_long(0x604), 0x703);
        CHECK_EQ(memcmp(&g_ram[0x700], "xyz", 3), 0);
        CHECK_EQ(ser_irq(), false);
        CHECK_EQ(get_long(0x600), 5);           /* no further TX interrupt */
    }
    else
        printf("ser_irq_test: RX check skipped (port 60001 in use)\n");

    close(rxs);
    ser_close();
    printf("ser_irq_test: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
