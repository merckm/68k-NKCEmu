/*
 * IO address decoding of the NKC
 *
 *   68008 (8 bit bus):  IO ports at 0xFFFF00..0xFFFFFF, port = address & 0xFF
 *   68000 (16 bit bus): IO ports at 0xFFFE00..0xFFFFFF, port = (address >> 1) & 0xFF,
 *                       the data is on the upper byte (even addresses), like the
 *                       Tang Nano SoC (nkc_gowin_top_tg68_40MHz.vhd: eab(23:9) all ones)
 */
#ifndef HEADER__IOADDR
#define HEADER__IOADDR

#include <stdbool.h>

#define CPU_TYPE_68008 68008
#define CPU_TYPE_68000 68000

/* Returns the IO port number (0..255) or -1 if the address is no IO address */
static inline int io_port(unsigned int address, bool cpu68000)
{
    address &= 0xFFFFFF;
    if (cpu68000)
        return (address >= 0xFFFE00) ? (int)((address >> 1) & 0xFF) : -1;
    return (address >= 0xFFFF00) ? (int)(address & 0xFF) : -1;
}

/* 68000: the SoC accesses IO ports only with the upper data strobe (even addresses);
   byte accesses to odd IO addresses read 0x00 and don't reach the port */
static inline bool io_odd_byte(unsigned int address, bool cpu68000)
{
    return cpu68000 && (address & 1);
}

#endif /* HEADER__IOADDR */
