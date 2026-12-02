/*
 * Unit test for the CPU bus accesses to IO ports (68k-nkcemu.c) of the 68008 and the
 * 68000 NKC, using the GDP X position registers (ports 0x78 / 0x79).
 *
 * 68000 (like the Tang Nano SoC): ports at 0xFFFE00 + 2 * port, data on the upper byte,
 * odd byte addresses don't reach the port, long accesses are two word accesses.
 */
#include <stdio.h>
#include <stdlib.h>
#include "gdp64.h"
#include "config.h"
#include "sdcard.h"

extern config g_config;
extern bool g_cpu68000;
extern gdp64 g_gdp;
unsigned int cpu_read_byte(unsigned int address);
unsigned int cpu_read_word(unsigned int address);
unsigned int cpu_read_long(unsigned int address);
void cpu_write_byte(unsigned int address, unsigned int value);
void cpu_write_word(unsigned int address, unsigned int value);
void cpu_write_long(unsigned int address, unsigned int value);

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

#define X_MSB_68000 0xFFFEF0u   /* port 0x78 */
#define X_LSB_68000 0xFFFEF2u   /* port 0x79 */

static void test_68000(void)
{
    g_cpu68000 = true;
    g_gdp.regs.penX = 0;

    /* GDP register 15 (port 0x7F at 0xFFFEFE): extension modes, readable (color build) */
#ifdef GDP_COLOR
    CHECK_EQ(cpu_read_byte(0xFFFEFE), 0x00);
    cpu_write_byte(0xFFFEFE, 0x03);
    CHECK_EQ(cpu_read_byte(0xFFFEFE), 0x03);
    cpu_write_byte(0xFFFEFE, 0xFE);
    CHECK_EQ(cpu_read_byte(0xFFFEFE), 0x02);
    cpu_write_byte(0xFFFEFE, 0x00);
#else
    CHECK_EQ(cpu_read_byte(0xFFFEFE), 0x00);
#endif

    /* byte accesses on even addresses */
    cpu_write_byte(X_MSB_68000, 0x01);
    cpu_write_byte(X_LSB_68000, 0x23);
    CHECK_EQ(g_gdp.regs.penX, 0x123);
    CHECK_EQ(cpu_read_byte(X_MSB_68000), 0x01);
    CHECK_EQ(cpu_read_byte(X_LSB_68000), 0x23);

    /* odd addresses don't reach the port, reads see the (zero) lower byte */
    cpu_write_byte(X_LSB_68000 + 1, 0x55);
    CHECK_EQ(g_gdp.regs.penX, 0x123);
    CHECK_EQ(cpu_read_byte(X_LSB_68000 + 1), 0x00);

    /* word: upper byte to / from the port, lower byte 0 */
    cpu_write_word(X_LSB_68000, 0x4567);
    CHECK_EQ(g_gdp.regs.penX, 0x145);
    CHECK_EQ(cpu_read_word(X_LSB_68000), 0x4500);
    CHECK_EQ(cpu_read_word(X_MSB_68000), 0x0100);

    /* long: two word accesses to port p and p+1 */
    cpu_write_long(X_MSB_68000, 0x01AA02BB);
    CHECK_EQ(g_gdp.regs.penX, 0x102);
    CHECK_EQ(cpu_read_long(X_MSB_68000), 0x01000200);

    /* unknown port: no IO, reads like an unused address */
    CHECK_EQ(cpu_read_word(0xFFFE1E), 0xFFFF);

    /* SPI interface: ports 0x00 / 0x01 at 0xFFFE00 / 0xFFFE02 (upper byte) */
    cpu_write_byte(0xFFFE00, 0xA2);
    CHECK_EQ(g_spi.ctrl, 0xA2);
    CHECK_EQ(cpu_read_byte(0xFFFE00), 0x01);
    CHECK_EQ(cpu_read_word(0xFFFE00), 0x0100);
    cpu_write_byte(0xFFFE02, 0xFF);
    CHECK_EQ(cpu_read_byte(0xFFFE02), 0xFF);
    cpu_write_word(0xFFFE00, 0x0000);
    CHECK_EQ(g_spi.ctrl, 0x00);
}

static void test_68008(void)
{
    g_cpu68000 = false;
    g_gdp.regs.penX = 0;

    cpu_write_byte(0xFFFF78, 0x01);
    cpu_write_byte(0xFFFF79, 0x23);
    CHECK_EQ(g_gdp.regs.penX, 0x123);
    CHECK_EQ(cpu_read_byte(0xFFFF79), 0x23);

    /* word access to X: both registers at once (GDP word special case) */
    cpu_write_word(0xFFFF78, 0x0145);
    CHECK_EQ(g_gdp.regs.penX, 0x145);
    CHECK_EQ(cpu_read_word(0xFFFF78), 0x0145);

    /* SPI interface: port 0x00 at 0xFFFF00 */
    cpu_write_byte(0xFFFF00, 0x82);
    CHECK_EQ(g_spi.ctrl, 0x82);
    CHECK_EQ(cpu_read_byte(0xFFFF00), 0x01);
    cpu_write_byte(0xFFFF01, 0xFF);
    CHECK_EQ(cpu_read_byte(0xFFFF01), 0xFF);
    cpu_write_byte(0xFFFF00, 0x00);

    /* 0xFFFE00 is no IO address on the 68008 */
    CHECK_EQ(cpu_read_byte(0xFFFEF0), 0xFF);
}

int main(void)
{
    setenv("SDL_VIDEODRIVER", "dummy", 0);
    if (SDL_Init(SDL_INIT_VIDEO) != 0)
    {
        printf("SDL_Init: %s\n", SDL_GetError());
        return 2;
    }
    g_config.gdp64XMag = 1;
    g_config.gdp64YMag = 1;
    gdp64_init();
    gdp64_reset();

    test_68000();
    test_68008();

    SDL_Quit();
    printf("nkc_io_test: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
