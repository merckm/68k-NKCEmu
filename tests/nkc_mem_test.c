/*
 * Unit test for the memory map (memmap.h / 68k-nkcemu.c) of the 68008 and the 68000 NKC.
 */
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include "memmap.h"
#include "gdp64.h"
#include "config.h"

extern bool g_cpu68000;
extern bool g_alwaysBoot;
extern unsigned int g_ramTop;
extern unsigned char g_ram[];
extern gdp64 g_gdp;
extern config g_config;
int getRomIndex(long addr);
long getRomAddress(const char *key);
void load_roms(void);
void set_ram_size(void);
void set_gp_rom_addr(void);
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

static void test_68000(void)
{
    g_cpu68000 = true;
    g_ramTop = MEM68000_ROM_START;      /* default RAM size of the 68000 */
    memset(g_ram, 0, MEM_SIZE);

    /* RAM up to 0x1CFFFF */
    cpu_write_long(0x000400, 0x12345678);
    CHECK_EQ(cpu_read_long(0x000400), 0x12345678);
    cpu_write_word(0x100000, 0xABCD);           /* above the 1 MB of the 68008 */
    CHECK_EQ(cpu_read_word(0x100000), 0xABCD);
    cpu_write_byte(0x1CFFFF, 0x5A);
    CHECK_EQ(cpu_read_byte(0x1CFFFF), 0x5A);

    /* GP ROM 0x1D0000..0x1DFFFF: readable, not writable */
    g_ram[0x1D0000] = 0x4E;
    g_ram[0x1D0001] = 0x71;
    CHECK_EQ(cpu_read_word(0x1D0000), 0x4E71);
    cpu_write_word(0x1D0000, 0x1111);
    cpu_write_byte(0x1DFFFF, 0x22);
    CHECK_EQ(cpu_read_word(0x1D0000), 0x4E71);
    CHECK_EQ(cpu_read_byte(0x1DFFFF), 0x00);

    /* GP RAM 0x1E0000..0x1EFFFF */
    cpu_write_long(0x1E0000, 0xCAFEBABE);
    CHECK_EQ(cpu_read_long(0x1E0000), 0xCAFEBABE);
    cpu_write_word(0x1EFFFE, 0x7777);
    CHECK_EQ(cpu_read_word(0x1EFFFE), 0x7777);

    /* unused addresses: reads 0xFF.., writes ignored */
    cpu_write_word(0x1F0000, 0x1234);
    CHECK_EQ(cpu_read_word(0x1F0000), 0xFFFF);
    CHECK_EQ(cpu_read_byte(0x200000), 0xFF);
    CHECK_EQ(cpu_read_long(0x400000), 0xFFFFFFFF);
    CHECK_EQ(cpu_read_word(0xA00000), 0xFFFF);           /* above the video RAM window */
    CHECK_EQ(cpu_read_word(0xFFFDFE), 0xFFFF);
}

static void test_68000_vram(void)
{
    g_cpu68000 = true;
    memset(g_gdp.vram, 0, sizeof(g_gdp.vram));
    g_gdp.actualReadPage = 2;

    /* page 2, y = 10, x = 5: 0x800000 + 2 * 0x40000 + 10 * 512 + 5 */
    const unsigned int a = 0x880000 + 10 * 512 + 5;
    g_gdp.contentChanged = 0;
    cpu_write_byte(a, 0xA0);
    CHECK_EQ(g_gdp.vram[2][10 * 512 + 5], 0xA0);
    CHECK_EQ(g_gdp.contentChanged, 1);               /* displayed page */
    CHECK_EQ(cpu_read_byte(a), 0xA0);
    CHECK_EQ(cpu_read_word(a - 1), 0x00A0);          /* big endian: x = 4 upper, x = 5 lower byte */
    CHECK_EQ(cpu_read_byte(a + 0x100000), 0xA0);     /* 0x900000 mirrors 0x800000 */

    /* page 1, long access */
    g_gdp.contentChanged = 0;
    cpu_write_long(0x840000, 0x11223344);
    CHECK_EQ(g_gdp.vram[1][0], 0x11);
    CHECK_EQ(g_gdp.vram[1][3], 0x44);
    CHECK_EQ(cpu_read_long(0x840000), 0x11223344);
    CHECK_EQ(g_gdp.contentChanged, 0);               /* page 1 is not displayed */

    /* page 3, last byte; word write */
    cpu_write_word(0x8FFFFE, 0xBEEF);
    CHECK_EQ(g_gdp.vram[3][GDP_VRAM_SIZE - 2], 0xBE);
    CHECK_EQ(g_gdp.vram[3][GDP_VRAM_SIZE - 1], 0xEF);

    /* pixels drawn by the GDP are visible for the CPU */
    g_gdp.vram[0][255 * 512 + 511] = 0x50;
    CHECK_EQ(cpu_read_byte(0x800000 + 255 * 512 + 511), 0x50);
    g_gdp.actualReadPage = 0;
}

static void test_68000_boot(void)
{
    g_cpu68000 = true;
    memset(g_ram, 0, MEM_SIZE);
    /* GP ROM with patched reset vectors */
    const unsigned char vectors[8] = {0x00, 0x01, 0x0A, 0x02, 0x00, 0x1D, 0x43, 0x2A};
    memcpy(&g_ram[0x1D0000], vectors, sizeof(vectors));
    g_ram[0x1D1234] = 0x99;
    g_ram[0x001234] = 0x11;

    /* after reset: ROM mirrored to every address, memory writes ignored */
    g_alwaysBoot = true;
    CHECK_EQ(cpu_read_long(0x000000), 0x00010A02);   /* SSP */
    CHECK_EQ(cpu_read_long(0x000004), 0x001D432A);   /* PC */
    CHECK_EQ(cpu_read_byte(0x051234), 0x99);         /* 64 KB mirror */
    cpu_write_byte(0x001234, 0x55);
    CHECK_EQ(g_ram[0x001234], 0x11);
    CHECK_EQ(g_alwaysBoot, true);

    /* first access to the ROM area: regular memory map */
    CHECK_EQ(cpu_read_word(0x1D432A), 0x0000);
    CHECK_EQ(g_alwaysBoot, false);
    CHECK_EQ(cpu_read_byte(0x001234), 0x11);
    cpu_write_byte(0x001234, 0x55);
    CHECK_EQ(cpu_read_byte(0x001234), 0x55);
}

static void test_ram_size(void)
{
    /* RamSize 1024 KB on the 68000: writes above are ignored, the GP RAM stays */
    g_cpu68000 = true;
    g_ramTop = 0x100000;
    memset(g_ram, 0, MEM_SIZE);
    cpu_write_word(0x0FFFFE, 0x1234);
    CHECK_EQ(cpu_read_word(0x0FFFFE), 0x1234);
    cpu_write_word(0x100000, 0x5678);
    CHECK_EQ(cpu_read_word(0x100000), 0x0000);
    cpu_write_word(0x1E0000, 0x9ABC);
    CHECK_EQ(cpu_read_word(0x1E0000), 0x9ABC);
    /* 68008 with 256 KB */
    g_cpu68000 = false;
    g_ramTop = 0x40000;
    cpu_write_byte(0x03FFFF, 0x11);
    cpu_write_byte(0x040000, 0x22);
    CHECK_EQ(cpu_read_byte(0x03FFFF), 0x11);
    CHECK_EQ(cpu_read_byte(0x040000), 0x00);
    g_ramTop = 0x80000;
}

static const char *write_file(const char *name, const unsigned char *data, size_t size)
{
    FILE *f = fopen(name, "wb");
    fwrite(data, 1, size, f);
    fclose(f);
    return name;
}

/* 68000: additional ROM from RomPath_100000 / RomSize_100000, RAM ends below it */
static void test_roms_68000(void)
{
    static unsigned char gp[MEM68000_ROM_SIZE], rom[0x1000];
    gp[2] = 0x10;                                        /* SSP 0x00001000 */
    gp[5] = 0x1D; gp[7] = 0x08;                          /* PC  0x001D0008 */
    rom[0] = 0xA5; rom[0xFFF] = 0x5A;

    CHECK_EQ(getRomAddress("RomPath_A2000"), 0xA2000);
    CHECK_EQ(getRomAddress("RomSize_100000"), 0x100000);
    CHECK_EQ(getRomIndex(0xA2000), 1);
    const int idx = getRomIndex(0x100000);
    CHECK_EQ(idx, MAX_FIXED_ROMS);
    CHECK_EQ(getRomIndex(0x100000), idx);                /* RomSize after RomPath: same slot */
    CHECK_EQ(getRomIndex(0x140000), MAX_FIXED_ROMS + 1);

    g_cpu68000 = true;
    memset(g_ram, 0, MEM_SIZE);
    g_config.gpRom68000 = (char *)write_file("nkc_mem_test_gp.rom", gp, sizeof(gp));
    g_config.roms[idx].path = (char *)write_file("nkc_mem_test_ext.rom", rom, sizeof(rom));
    g_config.roms[idx].size = sizeof(rom);
    g_config.ramSize = 0;
    load_roms();
    set_ram_size();
    CHECK_EQ(g_ramTop, 0x100000);
    CHECK_EQ(cpu_read_byte(0x100000), 0xA5);
    CHECK_EQ(cpu_read_byte(0x100FFF), 0x5A);
    cpu_write_byte(0x100000, 0x00);                      /* ROM is read only */
    CHECK_EQ(cpu_read_byte(0x100000), 0xA5);
    cpu_write_byte(0x0FFFFF, 0x77);
    CHECK_EQ(cpu_read_byte(0x0FFFFF), 0x77);

    remove(g_config.gpRom68000);
    remove(g_config.roms[idx].path);
    memset(&g_config.roms[MAX_FIXED_ROMS], 0, sizeof(g_config.roms[0]) * (MAX_ROMS - MAX_FIXED_ROMS));
    g_config.gpRom68000 = NULL;
    g_ramTop = 0x80000;
}

/* 68000: GP ROM at GPRomAddr68000 = 0x6E0000 (7 MB RAM), GP RAM behind it; the reset PC of a
   ROM built for 0x1D0000 is set to the ROM address */
static void test_68000_rom_addr(void)
{
    static unsigned char gp[MEM68000_ROM_SIZE];
    memset(gp, 0, sizeof(gp));
    gp[1] = 0x01; gp[2] = 0x0A; gp[3] = 0x02;            /* SSP 0x00010A02 */
    gp[5] = 0x1D; gp[6] = 0x43; gp[7] = 0x18;            /* PC  0x001D4318 */
    gp[0x100] = 0x4E; gp[0x101] = 0x75;

    g_cpu68000 = true;
    memset(g_ram, 0, MEM_SIZE);
    g_config.gpRomAddr68000 = 0x6E0000;
    set_gp_rom_addr();
    CHECK_EQ(MEM68000_GPRAM_START, 0x6F0000);
    g_config.gpRom68000 = (char *)write_file("nkc_mem_test_gp.rom", gp, sizeof(gp));
    g_config.ramSize = 0;
    g_ramTop = 0x80000;
    load_roms();
    set_ram_size();
    CHECK_EQ(g_ramTop, 0x6E0000);                        /* default RamSize: up to the GP ROM */
    CHECK_EQ(cpu_read_long(0x6E0004), 0x006E4318);       /* reset PC at the ROM address */
    CHECK_EQ(cpu_read_long(0x6E0000), 0x00010A02);       /* SSP unchanged */
    CHECK_EQ(cpu_read_word(0x6E0100), 0x4E75);

    cpu_write_long(0x6DFFFC, 0x11223344);                /* RAM up to 0x6DFFFF */
    CHECK_EQ(cpu_read_long(0x6DFFFC), 0x11223344);
    cpu_write_word(0x6E0100, 0x1111);                    /* ROM is read only */
    CHECK_EQ(cpu_read_word(0x6E0100), 0x4E75);
    cpu_write_long(0x6F0000, 0xCAFEBABE);                /* GP RAM */
    CHECK_EQ(cpu_read_long(0x6F0000), 0xCAFEBABE);
    cpu_write_word(0x6FFFFE, 0x7777);
    CHECK_EQ(cpu_read_word(0x6FFFFE), 0x7777);
    cpu_write_word(0x700000, 0x1234);                    /* unused */
    CHECK_EQ(cpu_read_word(0x700000), 0xFFFF);
    CHECK_EQ(cpu_read_word(0x1D0000), 0x0000);           /* old ROM address is RAM now */

    remove(g_config.gpRom68000);
    g_config.gpRom68000 = NULL;
    g_config.gpRomAddr68000 = MEM68000_ROM_DEFAULT;
    set_gp_rom_addr();
    g_ramTop = 0x80000;
}

static void test_68008(void)
{
    g_cpu68000 = false;
    g_ramTop = 0x80000;                 /* default RAM size of the 68008 */
    memset(g_ram, 0, MEM_SIZE);

    /* RAM 0..512 KB */
    cpu_write_long(0x07FFFC, 0x11223344);
    CHECK_EQ(cpu_read_long(0x07FFFC), 0x11223344);
    /* ROM area (not RAM): readable, not writable */
    g_ram[0x0D0000] = 0x60;
    cpu_write_byte(0x0D0000, 0x00);
    CHECK_EQ(cpu_read_byte(0x0D0000), 0x60);
    /* above 1 MB: 0xFF, no RAM */
    CHECK_EQ(cpu_read_byte(0x100000), 0xFF);
    cpu_write_byte(0x100000, 0x12);
    CHECK_EQ(g_ram[0x100000], 0x00);
    CHECK_EQ(cpu_read_word(0x1E0000), 0xFFFF);
    /* no video RAM window on the 68008 */
    memset(g_gdp.vram, 0, sizeof(g_gdp.vram));
    CHECK_EQ(cpu_read_byte(0x800000), 0xFF);
    cpu_write_byte(0x800000, 0x12);
    CHECK_EQ(g_gdp.vram[0][0], 0x00);
}

int main(void)
{
    test_68000();
    test_68000_vram();
    test_68000_boot();
    test_ram_size();
    test_roms_68000();
    test_68000_rom_addr();
    test_68008();
    printf("nkc_mem_test: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
