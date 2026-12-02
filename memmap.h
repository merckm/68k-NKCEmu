/*
 * Memory map of the NKC (RAM and ROM; IO is decoded in ioaddr.h)
 *
 *   68008: 1 MB address space 0x000000..0x0FFFFF, RAM / ROM areas from the configuration
 *          (isRam() in 68k-nkcemu.c), above 1 MB reads return 0xFF
 *   68000: like the Tang Nano SoC (nkc_gowin_top_tg68_40MHz.vhd), default GP ROM address 0x1D0000:
 *          0x000000..ROM-1     RAM (SDRAM, RamSize)
 *          ROM..ROM+0xFFFF     GP ROM (64 KB, read only), ROM = GPRomAddr68000 (64 KB aligned,
 *                              up to 0x6E0000: RAM and GP RAM are in the 8 MB SDRAM, whose last
 *                              1 MB 0x700000..0x7FFFFF is the GDP video RAM)
 *          ROM+0x10000..+0xFFFF GP RAM (64 KB)
 *          0x800000..0x9FFFFF  GDP video RAM window: 4 pages of 256 KB (0x900000 mirrors 0x800000),
 *                              offset = page * 0x40000 + y * 512 + x (one byte per pixel)
 *          other addresses: reads return 0xFF (no bus error), writes are ignored
 */
#ifndef HEADER__MEMMAP
#define HEADER__MEMMAP

#include <stdbool.h>

#define MEM_SIZE        0x700000    /* size of the emulated memory (RAM + ROMs): SDRAM without the 1 MB VRAM */
#define MEM_TOP_68008   0x0FFFFF

#define MEM68000_ROM_DEFAULT  0x1D0000
#define MEM68000_ROM_MAX      0x6E0000    /* FPGA: RAM / GP RAM in the SDRAM below its 1 MB VRAM (0x700000) */
#define MEM68000_ROM_SIZE     0x010000
#define MEM68000_GPRAM_SIZE   0x010000

extern unsigned int g_gpRomStart;          /* 68000: GP ROM address (GPRomAddr68000) */
#define MEM68000_ROM_START    g_gpRomStart
#define MEM68000_GPRAM_START  (g_gpRomStart + MEM68000_ROM_SIZE)
#define MEM68000_VRAM_START   0x800000

/* 68000: offset in the GDP video RAM window (0..0xFFFFF) or -1 (eab(23:21) = "100" in the SoC) */
static inline int mem_vram_offset(unsigned int address)
{
    address &= 0xFFFFFF;
    return ((address >> 21) == (MEM68000_VRAM_START >> 21)) ? (int)(address & 0xFFFFF) : -1;
}

/* Address is backed by the emulated memory (RAM or ROM) */
static inline bool mem_backed(unsigned int address, bool cpu68000)
{
    address &= 0xFFFFFF;
    if (cpu68000)
        return address < MEM68000_GPRAM_START + MEM68000_GPRAM_SIZE; /* RAM, ROM, GP RAM are contiguous */
    return address <= MEM_TOP_68008;
}

/* 68000: address is writable RAM (RAM 0..ram_top-1, GP RAM) */
static inline bool mem_ram_68000(unsigned int address, unsigned int ram_top)
{
    address &= 0xFFFFFF;
    return address < ram_top ||
           (address >= MEM68000_GPRAM_START && address < MEM68000_GPRAM_START + MEM68000_GPRAM_SIZE);
}

#endif /* HEADER__MEMMAP */
