/*
 * Unit test for the IO address decoding (ioaddr.h) of the 68008 and the 68000 NKC.
 */
#include <stdio.h>
#include "ioaddr.h"

static int failures = 0;

#define CHECK(cond)                                                          \
    do                                                                       \
    {                                                                        \
        if (!(cond))                                                         \
        {                                                                    \
            printf("%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                      \
        }                                                                    \
    } while (0)

static void test_68008(void)
{
    /* IO window 0xFFFF00..0xFFFFFF, port = low byte (port 0x00: SPI) */
    for (unsigned int a = 0xFF0000; a <= 0xFFFFFF; a++)
    {
        const int exp = (a >= 0xFFFF00) ? (int)(a & 0xFF) : -1;
        CHECK(io_port(a, false) == exp);
        CHECK(!io_odd_byte(a, false));
    }
    CHECK(io_port(0x000000, false) == -1);
    CHECK(io_port(0x0D0000, false) == -1);
    CHECK(io_port(0xFFFF70, false) == 0x70);
}

static void test_68000(void)
{
    /* IO window 0xFFFE00..0xFFFFFF, port = (address >> 1) & 0xFF */
    CHECK(io_port(0xFFFDFF, true) == -1);
    CHECK(io_port(0x1D0000, true) == -1);
    CHECK(io_port(0xFFFE00, true) == 0x00);
    CHECK(io_port(0xFFFFFE, true) == 0xFF);
    CHECK(io_port(0xFFFFFF, true) == 0xFF);
    /* addresses used by GP710-00.ROM */
    CHECK(io_port(0xFFFEE0, true) == 0x70);    /* GDP command / status */
    CHECK(io_port(0xFFFEC0, true) == 0x60);    /* GDP page */
    CHECK(io_port(0xFFFEF6, true) == 0x7B);    /* GDP Y LSB */
    CHECK(io_port(0xFFFF80, true) == 0xC0);    /* FLO2 command */
    CHECK(io_port(0xFFFED0, true) == 0x68);    /* key data */
    /* odd addresses select the same port, byte reads see the (zero) lower byte */
    CHECK(io_port(0xFFFEE1, true) == 0x70);
    CHECK(io_odd_byte(0xFFFEE1, true));
    CHECK(!io_odd_byte(0xFFFEE0, true));
    /* the CPU address bus has 24 bits */
    CHECK(io_port(0xFFFFFEE0u, true) == 0x70);
}

int main(void)
{
    test_68008();
    test_68000();
    printf("ioaddr_test: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
