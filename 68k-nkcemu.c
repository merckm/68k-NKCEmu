/**************************************************************************************
 *   Copyright (C) 2023,2024 by Martin Merck                                          *
 *   martin.merck@gmx.de                                                              *
 *                                                                                    *
 *   Permission is hereby granted, free of charge, to any person obtaining a copy     *
 *   of this software and associated documentation files (the "Software"), to deal    *
 *   in the Software without restriction, including without limitation the rights     *
 *   to use, copy, modify, merge, publish, distribute, sublicense, and/or sell        *
 *   copies of the Software, and to permit persons to whom the Software is            *
 *   furnished to do so, subject to the following conditions:                         *
 *                                                                                    *
 *   The above copyright notice and this permission notice shall be included in all   *
 *   copies or substantial portions of the Software.                                  *
 *                                                                                    *
 *   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR       *
 *   IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,         *
 *   FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE      *
 *   AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER           *
 *   LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,    *
 *   OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE    *
 *   SOFTWARE.                                                                        *
 *                                                                                    *
 **************************************************************************************/

/*
 * MC68000 simulation of the NDR Klein Computer
 *
 * Uses the example that came with the Musashi simulator as a skeleton to
 * build on.
 *
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdbool.h>
#include <fcntl.h>
#include <ctype.h>
#include <time.h>
#include <signal.h>
#include <yaml.h>

/* OS-dependant code to get a character from the user.
 */
#include <sys/types.h>
#include <sys/time.h>

#include "nkc.h"
#include <strings.h>
#include "68k-nkcemu.h"
#include "ioaddr.h"
#include "memmap.h"
#include "nkcgui.h"
#include "config.h"
#include "m68k.h"
#include "bankboot.h"
#include "key.h"
#include "gdp64.h"
#ifdef GDP_COLOR
#include "gdp_color.h"
#endif
#ifndef GDP_COLOR
#include "col256.h"
#endif
#include "bankboot.h"
#include "flo2.h"
#include "ioe.h"
#include "cas.h"
#include "centronics.h"
#include "promer.h"
#include "sound.h"
#include "uhr.h"
#include "ser.h"
#include "mouse.h"
#include "fpga_timer.h"
#include "sdcard.h"

/* Read/write macros */
#define READ_BYTE(BASE, ADDR) (BASE)[ADDR]
#define READ_WORD(BASE, ADDR) (((BASE)[ADDR] << 8) | \
                               (BASE)[(ADDR) + 1])
#define READ_LONG(BASE, ADDR) (((BASE)[ADDR] << 24) |       \
                               ((BASE)[(ADDR) + 1] << 16) | \
                               ((BASE)[(ADDR) + 2] << 8) |  \
                               (BASE)[(ADDR) + 3])

#define WRITE_BYTE(BASE, ADDR, VAL) (BASE)[ADDR] = (VAL) & 0xff
#define WRITE_WORD(BASE, ADDR, VAL)     \
    (BASE)[ADDR] = ((VAL) >> 8) & 0xff; \
    (BASE)[(ADDR) + 1] = (VAL) & 0xff
#define WRITE_LONG(BASE, ADDR, VAL)            \
    (BASE)[ADDR] = ((VAL) >> 24) & 0xff;       \
    (BASE)[(ADDR) + 1] = ((VAL) >> 16) & 0xff; \
    (BASE)[(ADDR) + 2] = ((VAL) >> 8) & 0xff;  \
    (BASE)[(ADDR) + 3] = (VAL) & 0xff

extern config g_config;
extern bankboot g_bb;
extern flo2 g_flo2;
extern cas g_cas;
#ifndef GDP_COLOR
extern col256 g_col;
#endif
extern gdp64 g_gdp;
extern cent g_cent;
extern promer g_promer;

int g_start_gp_ram = 0x0E0000;
bool g_cpu68000 = false;   /* 16 bit IO bus (68000) instead of 68008 */
bool g_alwaysBoot = false; /* 68000: GP ROM mirrored to all addresses after reset */
unsigned int g_ramTop = 0x80000; /* end of the RAM from address 0 (RamSize) */
unsigned int g_gpRomStart = MEM68000_ROM_DEFAULT; /* 68000: GP ROM address (GPRomAddr68000) */
static int g_vsyncIrqLevel = 0; /* interrupt level requested by VSYNC */
static int g_irqLevel = -1;     /* level passed to the CPU, -1: unknown */

/* 68000: access of size 1, 2 or 4 bytes to the GDP video RAM window (big endian) */
static bool vram_read(unsigned int address, int size, unsigned int *value)
{
    const int offset = g_cpu68000 ? mem_vram_offset(address) : -1;
    if (offset < 0)
        return false;
    unsigned int v = 0;
    for (int i = 0; i < size; i++)
        v = (v << 8) | gdp64_vram_read((offset + i) & 0xFFFFF);
    *value = v;
    return true;
}

static bool vram_write(unsigned int address, int size, unsigned int value)
{
    const int offset = g_cpu68000 ? mem_vram_offset(address) : -1;
    if (offset < 0)
        return false;
    for (int i = 0; i < size; i++)
        gdp64_vram_write((offset + i) & 0xFFFFF, (BYTE)(value >> (8 * (size - 1 - i))));
    return true;
}

/* Power-on / reset button: arm the 68000 boot mirror before the CPU reads the vectors */
static void boot_reset(void)
{
    g_alwaysBoot = g_cpu68000;
    fpga_timer_reset();
    spi_reset();
    ser_reset();
    g_irqLevel = -1;
}

#define IO_UNMAPPED 0x100u

int g_gdpWindowId;
#ifndef GDP_COLOR
int g_colWindowId;
#endif
int g_guiWindowId;

int g_extraSlice = 0;

/* Prototypes */
// void exit_error(char *fmt, ...);

// unsigned int cpu_read_byte(unsigned int address);
// unsigned int cpu_read_word(unsigned int address);
// unsigned int cpu_read_long(unsigned int address);
// void cpu_write_byte(unsigned int address, unsigned int value);
// void cpu_write_word(unsigned int address, unsigned int value);
// void cpu_write_long(unsigned int address, unsigned int value);
// void cpu_pulse_reset(void);
// void cpu_set_fc(unsigned int fc);
// int cpu_irq_ack(int level);

// void nmi_device_reset(void);
// void nmi_device_update(void);
// int nmi_device_ack(void);

void int_controller_set(unsigned int value);
void int_controller_clear(unsigned int value);

// void nkc_reset();

/* Data */
unsigned int g_quit = 0; /* 1 if we want to quit */
unsigned int g_nmi = 0;  /* 1 if nmi pending */

int g_trace = 0;
bool g_traceFunc = false;

unsigned int g_int_controller_pending = 0;     /* list of pending interrupts */
unsigned int g_int_controller_highest_int = 0; /* Highest pending interrupt */

unsigned char g_rom[MAX_BBROM + 1]; /* ROM */
unsigned char g_ram[MEM_SIZE + 3];  /* RAM and ROMs (+3: word / long reads at the end) */

unsigned int g_fc; /* Current function code from CPU */

struct timeval oldtime;
struct timeval oldtime2;
struct timeval akttime;

/* -------------------------------------------------------------------- */
/* Helper fuunctions                                                    */
/* -------------------------------------------------------------------- */
void memdump(int start, int end)
{
    int i = 0;
    while (start < end && start < MEM_SIZE)
    {
        if ((i++ & 0x0f) == 0)
            fprintf( stdout,"\r\n%08x:", start);
        fprintf( stdout,"%02x ", g_ram[start++]);
    }
}

void termination_handler(int signum)
{
    int i;

    ser_close();
    flo2_close_drives();
    saveConfig("./config.yaml");

    log_info( "Final PC=%08x", m68k_get_reg(NULL, M68K_REG_PC));

    exit(0);
}

/*
  Print some information on the instruction and state.
 */
void trace()
{
    static char buff[100];
    static char buff2[100];
    static unsigned int pc, instr_size;

    g_traceFunc = true;
    pc = m68k_get_reg(NULL, M68K_REG_PC);

    char buf[256];

    m68k_disassemble(buf, pc, M68K_CPU_TYPE_68000);
    if (pc < 0xFFFFFF)
    {
        fprintf( stdout,"%06x:%-22s   A0:%08x A1:%08x A2:%08x A3:%08x A4:%08x A5:%08x A6:%08x A7:%08x\r\n", pc, buf,
                m68k_get_reg(NULL, M68K_REG_A0),
                m68k_get_reg(NULL, M68K_REG_A1),
                m68k_get_reg(NULL, M68K_REG_A2),
                m68k_get_reg(NULL, M68K_REG_A3),
                m68k_get_reg(NULL, M68K_REG_A4),
                m68k_get_reg(NULL, M68K_REG_A5),
                m68k_get_reg(NULL, M68K_REG_A6),
                m68k_get_reg(NULL, M68K_REG_A7));
        fprintf( stdout,"       SR:%08x              D0:%08x D1:%08x D2:%08x D3:%08x D4:%08x D5:%08x D6:%08x D7:%08x\r\n",
                m68k_get_reg(NULL, M68K_REG_SR),
                m68k_get_reg(NULL, M68K_REG_D0),
                m68k_get_reg(NULL, M68K_REG_D1),
                m68k_get_reg(NULL, M68K_REG_D2),
                m68k_get_reg(NULL, M68K_REG_D3),
                m68k_get_reg(NULL, M68K_REG_D4),
                m68k_get_reg(NULL, M68K_REG_D5),
                m68k_get_reg(NULL, M68K_REG_D6),
                m68k_get_reg(NULL, M68K_REG_D7));
        fflush(stdout);

    }
    g_traceFunc = false;

    if (io_port(pc, g_cpu68000) >= 0)
        termination_handler(0);
}

void nkc_reset(void)
{
    flo2_close_drives();
    saveConfig("./config.yaml");

    boot_reset();
    m68k_pulse_reset();
    cpu_pulse_reset();
}

/* Exit with an error message.  Use printf syntax. */
void exit_error(char *fmt, ...)
{
    va_list args;

    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fprintf(stderr, "\n");

    exit(EXIT_FAILURE);
}

void init_windows(bool windowed)
{
    int i;
    /* Initialize Graphics Window */
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_JOYSTICK) == -1)
    {
        log_error("Can't init SDL:  %s\n", SDL_GetError());
        exit_error("Can't initialize SDL. Error: %s",SDL_GetError());
    }
    // Audio is optional (e.g. host without sound card), sound_reset() then disables the output.
    // "SoundDriver: none" skips the audio initialisation (SDL can crash e.g. in WSL without audio).
    const char *sound = g_config.soundDriver;
    if (sound != NULL && (strcasecmp(sound, "none") == 0 || strcasecmp(sound, "off") == 0 ||
                          strcasecmp(sound, "disabled") == 0))
    {
        log_info("Sound disabled by configuration (SoundDriver: %s)", sound);
    }
    else if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
    {
        log_warn("Can't init SDL audio: %s", SDL_GetError());
    }
    atexit(SDL_Quit);

    SDL_ShowCursor(SDL_TRUE);

    g_gdpWindowId = gdp64_init();
    g_guiWindowId = gui_init();
#ifndef GDP_COLOR
    g_colWindowId = col_init();
#endif
    SDL_RaiseWindow(g_gdp.window);
}

void handle_event()
{
    SDL_Event event;
    /* first read Key if available */
    while (SDL_PollEvent(&event))
    {
        if (event.type == SDL_QUIT)
        {
            SDL_Quit();
            termination_handler(0);
        }

        if (event.type == SDL_WINDOWEVENT)
        {
            if (event.window.event == SDL_WINDOWEVENT_CLOSE)
            {
                SDL_Quit();
                termination_handler(0);
            }
        }
        if (event.window.windowID == g_gdpWindowId)
        {
            gdp64_event(&event);
            const bool mouseKey = mouse_event(&event);

            if (event.type == SDL_KEYDOWN)
            {
                /* first evaluate simulation keys */
                if ((event.key.keysym.mod & KMOD_ALT) && event.key.keysym.sym == SDLK_F2 && g_cas.cas_file != NULL)
                {
                    fseek(g_cas.cas_file, 0, SEEK_SET);
                    g_cas.pos = 0;
                }
                if ((event.key.keysym.mod & KMOD_ALT) && event.key.keysym.sym == SDLK_F3)
                {
                    nkc_reset();
                }
                if ((event.key.keysym.mod & KMOD_ALT) && event.key.keysym.sym == SDLK_F4)
                {
                    toggle_trace();
                }
            }
            if (g_gdp.isGuiScreen)
                gui_event(&event);
            else if (!mouseKey)
                key_event(&event);
            if (event.type == SDL_JOYAXISMOTION)
                log_debug("Joystick-Event");
            ioe_event(&event);
        }

        if (event.window.windowID == g_guiWindowId)
        {
            if (!g_gdp.isGuiScreen && (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP))
                key_event(&event);
            else
                gui_event(&event);
        }
        if( (event.type == SDL_JOYAXISMOTION) ||
            (event.type == SDL_JOYBUTTONDOWN) ||
            (event.type == SDL_JOYBUTTONUP) )
        {
            ioe_event(&event);
        }
    }
}

/*
 68000 boot like the SoC (always_boot in nkc_gowin_top_tg68_40MHz.vhd): after a reset the
 GP ROM is mirrored to every address, so the reset vectors are read from the ROM. Memory
 writes are ignored meanwhile. The first access to the ROM area enables the regular memory map.
 Returns true while the mirror is active.
 */
static bool boot_mirror(unsigned int address)
{
    if (!g_alwaysBoot)
        return false;
    if ((address & 0xFFFFFF) - MEM68000_ROM_START < MEM68000_ROM_SIZE)
    {
        g_alwaysBoot = false;
        log_info("Boot: first access to the GP ROM (%06X), regular memory map active", address & 0xFFFFFF);
        return false;
    }
    return true;
}

#define BOOT_ROM_ADDR(address) (MEM68000_ROM_START + ((address) & (MEM68000_ROM_SIZE - 1)))

/* 68008: RAM is hard coded here from 0-512kB, and 32kB after the system EPROMs.          */
/* For COL256 16kB memory is mapped to RAM from 0xCC000 to 0xD0000 or 0xEC000 to 0xF0000. */
/* 68000: fixed memory map of the SoC, see memmap.h                                        */
bool isRam(unsigned int address)
{
    if (g_cpu68000)
        return mem_ram_68000(address, g_ramTop);
    if (g_bb.bb_enabled)
        if (address < 0x8000)
            return false;
    if (address < g_ramTop) // Ram für CP/M (RamSize, default 512 K)
        return true;
#ifndef GDP_COLOR
    if ((address >= g_config.col256RAMAddr) && (address < g_config.col256RAMAddr + 0x3FFF) && g_col.col_active) // Ram for Col256
        return true;
#endif
    if ((address >= g_start_gp_ram) && (address < g_start_gp_ram + 0x8000)) // Ram für das Grundprogramm
        return true;
    return false;
}

/* Read an IO port; returns IO_UNMAPPED for unknown ports */
static unsigned int io_read_byte(int port, unsigned int address)
{
    switch (port)
    {
    case IOE_PORT_A:
        return ioe_p30_in();
    case IOE_PORT_B:
        return ioe_p31_in();
    case SOUND_ADR:
    case SOUND_JADOS_ADR:
        return sound_p40_in();
    case SOUND_DATA:
    case SOUND_JADOS_DATA:
        return sound_p41_in();
    case CENT_DAT:
        return cent_p48_in();
        return 0;
    case CENT_STB:
        return cent_p49_in();
        return 0;
    case KEY_DATA:
        return key_p68_in();
    case KEY_DIP:
        return key_p69_in();
    case KEY_CTRL:
        return key_p6a_in();
    case KEY_RAW:
        return key_p6b_in();
#ifdef GDP_COLOR
    case COLOR_A0:
    case COLOR_A1:
    case COLOR_CLUT_ADDR:
    case COLOR_CLUT_HIGH:
    case COLOR_CLUT_LOW:
    case COLOR_CLUT_MED:
        return gdp_color_in((uint8_t)port);
#endif
    case GDP_PAGE:
        return gdp64_p60_in();
    case GDP_SCROLL:
        return gdp64_p61_in();
    case GDP_CMD:
        return gdp64_p70_in();
    case GDP_CMD + 1:
        return gdp64_p71_in();
    case GDP_CMD + 2:
        return gdp64_p72_in();
    case GDP_CMD + 3:
        return gdp64_p73_in();
    case GDP_CMD + 4:
        return 0;
    case GDP_CMD + 5:
        return gdp64_p75_in();
    case GDP_CMD + 6:
        return 0;
    case GDP_CMD + 7:
        return gdp64_p77_in();
    case GDP_CMD + 8:
        return gdp64_p78_in();
    case GDP_CMD + 9:
        return gdp64_p79_in();
    case GDP_CMD + 10:
        return gdp64_p7A_in();
    case GDP_CMD + 11:
        return gdp64_p7B_in();
    case GDP_CMD + 12:
        return 0;
    case GDP_CMD + 13:
        return 0;
    case GDP_CMD + 14:
        return 0;
    case GDP_CMD + 15:          // extension modes (GDP color extension), like gdp_decoder.vhd
#ifdef GDP_COLOR
        return gdp_color_get_mode();
#else
        return 0;
#endif
    case PROM_DAT:
        return promer_p80_in();
    case PROM_A1:
        return promer_p81_in();
    case PROM_A2:
        return promer_p82_in();
    case FLO2_CMD:
        return flo2_pC0_in();
    case FLO2_TRACK:
        return flo2_pC1_in();
    case FLO2_SECT:
        return flo2_pC2_in();
    case FLO2_DATA:
        return flo2_pC3_in();
    case FLO2_ADDI:
        return flo2_pC4_in();
    case BANKBOOT:
        log_debug("Reading BANKBOOT register %#010x", address);
        return bank_pC8_in();
    case CAS_CMD:
        return cas_pCA_in();
    case CAS_DATA:
        return cas_pCB_in();
#ifndef GDP_COLOR
    case COL_ADDR:
    case COL_JADOS_ADDR:
        return col_pCC_in();
    case COL_DATA:
    case COL_JADOS_DATA:
        return col_pCD_in();
    case COL_PAGE:
    case COL_JADOS_PAGE:
        return col_pCE_in();
#endif
    case UHR_DATA:
        return uhr_pFE_in();
    case SER_DATA:
        return ser_pF0_in();
    case SER_STATUS:
        return ser_pF1_in();
    case SER_COMMAND:
        return ser_pF2_in();
    case SER_CONTROL:
        return ser_pF3_in();
    case MOUSE_KEY:
    case MOUSE_UP:
    case MOUSE_DOWN:
    case MOUSE_LEFT:
    case MOUSE_RIGHT:
        return bus_mouse_in((unsigned int)(port - MOUSE_BASE));
    case FPGA_TIMER_CTRL:
    case FPGA_TIMER_TRH:
    case FPGA_TIMER_TRL:
        return bus_fpga_timer_in((unsigned int)(port - FPGA_TIMER_BASE));
    case SPI_CTRL:
    case SPI_DATA:
        return spi_in((unsigned int)port);
    case UNKNOWN:
        return 0;
    default:
        log_debug("I/O byte read from UNKNOWN address %#010x", address);
        return IO_UNMAPPED;
    }
}

/* Read data from RAM or a device */
unsigned int cpu_read_byte(unsigned int address)
{
    if( g_traceFunc == false )
        g_extraSlice += g_config.numWaitStates;

    if (boot_mirror(address))
        return READ_BYTE(g_ram, BOOT_ROM_ADDR(address));

#ifndef GDP_COLOR
    // Read Memory from COL 256
    if ((address >= g_config.col256RAMAddr) && (address <= g_config.col256RAMAddr + 0x3FFF) && g_col.col_active)
        return col_getPixel(address);
#endif

    const int port = io_port(address, g_cpu68000);
    if (port >= 0)
    {
        if (io_odd_byte(address, g_cpu68000))
            return 0x00;
        const unsigned int value = io_read_byte(port, address);
        if (value != IO_UNMAPPED)
            return value;
    }

    unsigned int vram;
    if (vram_read(address, 1, &vram))
        return vram;

    if (g_bb.bb_enabled && address <= 0x2000)
        return READ_BYTE(g_rom, address);
    else
    {
        if (mem_backed(address, g_cpu68000))     // HINT: g_ram contains RAM and standard ROMs, g_rom only Bankboot rom
            return READ_BYTE(g_ram, address);
        else
            return 0xFF;

    }
}

/*
 68000 word read of an IO port: the SoC delivers the data on the upper byte,
 the lower byte is 0. Returns false for unknown ports.
 */
static bool io_read_word16(unsigned int address, unsigned int *value)
{
    const int port = io_port(address, true);
    const unsigned int data = (port >= 0) ? io_read_byte(port, address) : IO_UNMAPPED;
    if (data == IO_UNMAPPED)
        return false;
    *value = data << 8;
    return true;
}

unsigned int cpu_read_word(unsigned int address)
{
    if( g_traceFunc == false )
        g_extraSlice += (4 + (2 * g_config.numWaitStates));

    if (boot_mirror(address))
        return READ_WORD(g_ram, BOOT_ROM_ADDR(address));

    if (g_bb.bb_enabled && address <= 0x2000)
        return READ_WORD(g_rom, address);

    const int port = io_port(address, g_cpu68000);
    if (port >= 0 && g_cpu68000)
    {
        unsigned int value;
        if (io_read_word16(address, &value))
            return value;
        log_debug("I/O word read from UNKNOWN address %#010x", address);
    }
    else if (port >= 0)
    {
        switch (port)
        {
        case GDP_CMD + 8:
            return gdp64_p78_in_word();
        case GDP_CMD + 10:
            return gdp64_p7A_in_word();
        default:
            log_debug("I/O word read from UNKNOWN address %#010x", address);
            break;
        }
    }

#ifndef GDP_COLOR
    // Read Memory from COL 256
    if ((address >= g_config.col256RAMAddr) && (address <= g_config.col256RAMAddr + 0x3FFF) && g_col.col_active)
        return col_getWord(address);
#endif

    unsigned int vram;
    if (vram_read(address, 2, &vram))
        return vram;

    if (mem_backed(address, g_cpu68000))
        return READ_WORD(g_ram, address);
    else
        return 0xFFFF;
}

unsigned int cpu_read_long(unsigned int address)
{
    if( g_traceFunc == false )
        g_extraSlice += (8 + (4 * g_config.numWaitStates));

    if (boot_mirror(address))
        return READ_LONG(g_ram, BOOT_ROM_ADDR(address));

    if (g_bb.bb_enabled && address <= 0x2000)
        return READ_LONG(g_rom, address);

    if (io_port(address, g_cpu68000) >= 0)
    {
        if (g_cpu68000)
        {
            /* two word accesses: port p (bits 31..16) and port p+1 (bits 15..0) */
            unsigned int hi, lo;
            if (!io_read_word16(address, &hi))
                hi = 0xFFFF;
            if (!io_read_word16(address + 2, &lo))
                lo = 0xFFFF;
            return (hi << 16) | lo;
        }
        log_debug("I/O long read from UNKNOWN address %#010x", address);
    }

#ifndef GDP_COLOR
    // Read Memory from COL 256
    if ((address >= g_config.col256RAMAddr) && (address <= g_config.col256RAMAddr + 0x3FFF) && g_col.col_active)
        return col_getLong(address);
#endif

    // if(address >= 0x000064 && address <= 0x00007C) {
    //     log_debug("Reading 68000 interrupt vector %08X,  %08X", address, READ_LONG(g_ram, address));
    // }

    unsigned int vram;
    if (vram_read(address, 4, &vram))
        return vram;

    if (mem_backed(address, g_cpu68000))
        return READ_LONG(g_ram, address);
    else
        return 0xFFFFFFFF;
}

/* Write an IO port; returns false for unknown ports */
static bool io_write_byte(int port, unsigned int value, unsigned int address)
{
    switch (port)
    {
    case SPI_CTRL:
    case SPI_DATA:
        spi_out((unsigned int)port, value & 0xff);
        return true;
    case IOE_PORT_A:
        ioe_p30_out(value & 0xff);
        return true;
    case IOE_PORT_B:
        ioe_p31_out(value & 0xff);
        return true;
    case SOUND_ADR:
    case SOUND_JADOS_ADR:
        sound_p40_out(value & 0xff);
        return true;
    case SOUND_DATA:
    case SOUND_JADOS_DATA:
        sound_p41_out(value & 0xff);
        return true;
    case CENT_DAT:
        cent_p48_out(value & 0xff);
        return true;
    case CENT_STB:
        cent_p49_out(value & 0xff);
        return true;
    case KEY_DATA:
        key_p68_out(value & 0xff);
        return true;
    case COLOR_A0:
    case COLOR_A1:
#ifdef GDP_COLOR
    case COLOR_CLUT_ADDR:
    case COLOR_CLUT_HIGH:
    case COLOR_CLUT_LOW:
    case COLOR_CLUT_MED:
        gdp_color_out((uint8_t)port, value & 0xff);
#endif
        return true;
    case KEY_DIP:
        key_p69_out(value & 0xff);
        return true;
    case KEY_CTRL:
        key_p6a_out(value & 0xff);
        return true;
    case KEY_RAW:
        key_p6b_out(value & 0xff);
        return true;
    case GDP_PAGE:
        gdp64_p60_out(value & 0xff);
        return true;
    case GDP_SCROLL:
        gdp64_p61_out(value & 0xff);
        return true;
    case GDP_CMD:               // Status register
        gdp64_p70_out(value & 0xff);
        return true;
    case GDP_CMD + 1:           // CTRL1 register
        gdp64_p71_out(value & 0xff);
        return true;
    case GDP_CMD + 2:           // CTRL2 register
        gdp64_p72_out(value & 0xff);
        return true;
    case GDP_CMD + 3:           // CSIZE register
        gdp64_p73_out(value & 0xff);
        return true;
    case GDP_CMD + 4:           // NOT USED
        return true;
    case GDP_CMD + 5:           // DELTAX register
        gdp64_p75_out(value & 0xff);
        return true;
    case GDP_CMD + 6:           // NOT USED
        return true;
    case GDP_CMD + 7:           // DELTAY register
        gdp64_p77_out(value & 0xff);
        return true;
    case GDP_CMD + 8:           // X register MSB
        gdp64_p78_out(value & 0xff);
        return true;
    case GDP_CMD + 9:           // X register LSB
        gdp64_p79_out(value & 0xff);
        return true;
    case GDP_CMD + 10:          // Y register MSB
        gdp64_p7A_out(value & 0xff);
        return true;
    case GDP_CMD + 11:          // Y register LSB
        gdp64_p7B_out(value & 0xff);
        return true;
    case GDP_CMD + 12:          // X-Lghtpen
    case GDP_CMD + 13:          // Y-Lightpen
        return true;
    case GDP_CMD + 14:          // user character set (GDP936X color extension)
#ifdef GDP_COLOR
        gdp64_p7E_out(value & 0xff);
#endif
        return true;
    case GDP_CMD + 15:          // color mode (GDP color extension)
#ifdef GDP_COLOR
        gdp_color_set_mode(value & 0xff);
#endif
        return true;
    case PROM_DAT:
        promer_p80_out(value & 0xff);
        return true;
    case PROM_A1:
        promer_p81_out(value & 0xff);
        return true;
    case PROM_A2:
        promer_p82_out(value & 0xff);
        return true;
    case FLO2_CMD:
        flo2_pC0_out(value & 0xff);
        return true;
    case FLO2_TRACK:
        flo2_pC1_out(value & 0xff);
        return true;
    case FLO2_SECT:
        flo2_pC2_out(value & 0xff);
        return true;
    case FLO2_DATA:
        flo2_pC3_out(value & 0xff);
        return true;
    case FLO2_ADDI:
        flo2_pC4_out(value & 0xff);
        return true;
    case BANKBOOT:
        bank_pC8_out(value & 0xff);
        return true;
    case CAS_CMD:
        cas_pCA_out(value & 0xff);
        return true;
    case CAS_DATA:
        cas_pCB_out(value & 0xff);
        return true;
#ifndef GDP_COLOR
    case COL_ADDR:
    case COL_JADOS_ADDR:
        col_pCC_out(value & 0xff);
        return true;
    case COL_DATA:
    case COL_JADOS_DATA:
        col_pCD_out(value & 0xff);
        return true;
    case COL_PAGE:
    case COL_JADOS_PAGE:
        col_pCE_out(value & 0xff);
        return true;
#endif
    case UHR_DATA:
        uhr_pFE_out(value & 0xff);
        return true;
    case SER_DATA:
        ser_pF0_out(value & 0xff);
        return true;
    case SER_STATUS:
        ser_pF1_out(value & 0xff);
        return true;
    case SER_COMMAND:
        ser_pF2_out(value & 0xff);
        return true;
    case SER_CONTROL:
        ser_pF3_out(value & 0xff);
        return true;
    case MOUSE_KEY:
    case MOUSE_UP:
    case MOUSE_DOWN:
    case MOUSE_LEFT:
    case MOUSE_RIGHT:
        bus_mouse_out((unsigned int)(port - MOUSE_BASE), value & 0xFFu);
        return true;
    case FPGA_TIMER_CTRL:
    case FPGA_TIMER_TRH:
    case FPGA_TIMER_TRL:
        bus_fpga_timer_out((unsigned int)(port - FPGA_TIMER_BASE), value & 0xFFu);
        return true;
    case UNKNOWN:
        return true;
    default:
        log_debug("I/O byte write to UNKNOWN address %#010x = %04x", address, value);
        return false;
    }
}

/* Write data to RAM or a device */
void cpu_write_byte(unsigned int address, unsigned int value)
{
    if( g_traceFunc == false )
        g_extraSlice += g_config.numWaitStates;

#ifndef GDP_COLOR
    // Set Pixel in COL256 memory
    if ((address >= g_config.col256RAMAddr) && (address <= g_config.col256RAMAddr + 0x3FFF) && g_col.col_active)
        col_setPixel(address, value & 0xff);
#endif

    const int port = io_port(address, g_cpu68000);
    if (port >= 0)
    {
        /* 68000: the SoC accesses IO ports only with the upper data strobe (even addresses) */
        if (io_odd_byte(address, g_cpu68000))
            return;
        if (io_write_byte(port, value, address))
            return;
    }

    if (boot_mirror(address))
        return;
    if (vram_write(address, 1, value))
        return;
    if (isRam(address))
    {
        WRITE_BYTE(g_ram, address, value);
    }
}

void cpu_write_word(unsigned int address, unsigned int value)
{
    if( g_traceFunc == false )
        g_extraSlice += (4 + (2 * g_config.numWaitStates));

    const int port = io_port(address, g_cpu68000);
    if (port >= 0 && g_cpu68000)
    {
        /* 68000: the port gets the upper byte */
        if (io_write_byte(port, (value >> 8) & 0xFF, address))
            return;
    }
    else if (port >= 0)
    {
        switch (port)
        {
        case GDP_CMD+2:             // X register
            gdp64_p72_out_word(value);
            return;
        case GDP_CMD+8:             // X register
            gdp64_p78_out_word(value);
            return;
        case GDP_CMD+10:            // Y register
            gdp64_p7A_out_word(value);
            return;
        default:
            log_info("I/O word write to UNKNOWN address %#010x = %06x", address, value);
            break;
        }
    }

    if (boot_mirror(address))
        return;
    if (vram_write(address, 2, value))
        return;
    if (isRam(address))
    {
        // Set Word in COL256 memory

#ifndef GDP_COLOR
        if ((address >= g_config.col256RAMAddr) && (address <= g_config.col256RAMAddr + 0x3FFF) && g_col.col_active)
            col_setWord(address, value);
#endif

        WRITE_WORD(g_ram, address, value);
    }
}

void cpu_write_long(unsigned int address, unsigned int value)
{
    if( g_traceFunc == false )
        g_extraSlice += (8 + (4 * g_config.numWaitStates));

    const int port = io_port(address, g_cpu68000);
    if (port >= 0)
    {
        if (g_cpu68000)
        {
            /* two word accesses: port p gets bits 31..24, port p+1 bits 15..8 */
            const int port2 = io_port(address + 2, true);
            const bool known = io_write_byte(port, (value >> 24) & 0xFF, address);
            if (port2 >= 0)
                io_write_byte(port2, (value >> 8) & 0xFF, address + 2);
            if (known)
                return;
        }
        else
            log_debug("I/O long write to UNKNOWN address %#010x = %08x", address, value);
    }

    if (boot_mirror(address))
        return;
    if (vram_write(address, 4, value))
        return;
    if (isRam(address))
    {
        // Set Word in COL256 memory
#ifndef GDP_COLOR
        if ((address >= g_config.col256RAMAddr) && (address <= g_config.col256RAMAddr + 0x3FFF) && g_col.col_active)
            col_setLong(address, value);
        else
            WRITE_LONG(g_ram, address, value);
#else
            WRITE_LONG(g_ram, address, value);
#endif
    }
    else
        return;
}

/* Called when the CPU pulses the RESET line */
void cpu_pulse_reset(void)
{
    g_nmi = 0;
    if (!g_cpu68000)
        bank_reset();       /* the 68000 SoC has no bank boot */
    gdp64_reset();
    key_reset();
#ifndef GDP_COLOR
    col_reset();
#endif
    flo2_reset();
    cas_reset();
    //ioe_reset(g_config.joystickA, g_config.joystickB);
    cent_reset();
    promer_reset();
    uhr_reset();
    sound_reset(g_config.soundDriver);
}

/* Called when the CPU changes the function code pins */
void cpu_set_fc(unsigned int fc)
{
    g_fc = fc;
}

unsigned int m68k_read_disassembler_16(unsigned int address)
{
    return cpu_read_word(address);
}

unsigned int m68k_read_disassembler_32(unsigned int address)
{
    return cpu_read_long(address);
}

/*
 68000: load the GP ROM to GPRomAddr68000 (default 0x1D0000) and check its vectors. The SoC
 reads the reset vectors from the mirrored ROM, so the reset PC must be the physical ROM
 address. It is set here to the configured ROM address (offset in the ROM is kept), so the
 same ROM image runs at every address. On the FPGA the ROM must be built for its address.
 */
static void load_rom_68000(void)
{
    const char *romFile = g_config.gpRom68000;
    FILE *file;

    if (romFile == NULL || romFile[0] == '\0')
        exit_error("CPUType 68000: no GP ROM configured (GPRom68000)");
    if ((file = fopen(romFile, "rb")) == NULL)
        exit_error("Unable to open %s", romFile);
    const size_t n = fread(g_ram + MEM68000_ROM_START, 1, MEM68000_ROM_SIZE, file);
    fclose(file);
    if (n < 8)
        exit_error("Error reading %s", romFile);
    log_info("Read %u bytes of GP ROM %s to %06X.", (unsigned int)n, romFile, MEM68000_ROM_START);

    const unsigned int ssp = READ_LONG(g_ram, MEM68000_ROM_START);
    const unsigned int pc = READ_LONG(g_ram, MEM68000_ROM_START + 4);
    const unsigned int romPc = MEM68000_ROM_START + (pc & (MEM68000_ROM_SIZE - 1));
    if (pc != romPc)
    {
        WRITE_LONG(g_ram, MEM68000_ROM_START + 4, romPc);
        log_info("GP ROM reset vector PC=%08X set to the ROM address %06X", pc, romPc);
    }
    else
        log_info("GP ROM reset vector: PC=%08X, SSP=%08X", pc, ssp);
    if ((ssp & 1) || !mem_ram_68000(ssp - 1, g_ramTop))
        log_warn("GP ROM reset vector SSP=%08X doesn't point to RAM", ssp);
}

/* 68000: GP ROM address from GPRomAddr68000 (64 KB aligned, GP ROM + GP RAM below the video RAM) */
void set_gp_rom_addr(void)
{
    const unsigned long addr = g_config.gpRomAddr68000;
    if (addr < 0x10000 || addr > MEM68000_ROM_MAX || (addr & 0xFFFF) != 0)
        exit_error("GPRomAddr68000 %06lX: must be 64 KB aligned, 0x010000..0x%06X", addr, MEM68000_ROM_MAX);
    g_gpRomStart = (unsigned int)addr;
    if (g_cpu68000)
        log_info("GP ROM %06X-%06X, GP RAM %06X-%06X", MEM68000_ROM_START, MEM68000_ROM_START + MEM68000_ROM_SIZE - 1,
                 MEM68000_GPRAM_START, MEM68000_GPRAM_START + MEM68000_GPRAM_SIZE - 1);
}

/*
 RAM from address 0 with the size of RamSize (KB). Above it, writes are ignored (unused
 addresses), so the RAM test of the GP / JADOS finds the configured size.
 68008: up to the first configured ROM, 68000: up to the first configured ROM or the GP ROM (GPRomAddr68000).
 */
void set_ram_size(void)
{
    unsigned int max = MEM68000_ROM_START;
    unsigned int def = MEM68000_ROM_START;
    if (!g_cpu68000)
    {
        def = 0x80000;
        max = MEM_TOP_68008 + 1;
    }
    for (int idx = 0; idx < MAX_ROMS; idx++)
        if (g_config.roms[idx].path != NULL && g_config.roms[idx].path[0] != '\0' &&
            g_config.roms[idx].size > 0 && g_config.roms[idx].start < max)
            max = g_config.roms[idx].start;
    unsigned int top = g_config.ramSize > 0 ? (unsigned int)g_config.ramSize * 1024u : def;
    if (top < 0x10000)
    {
        log_warn("RamSize %d KB too small, using 64 KB", g_config.ramSize);
        top = 0x10000;
    }
    if (top > max)
    {
        log_warn("RamSize %d KB overlaps the ROMs, limited to %u KB", g_config.ramSize, max / 1024);
        top = max;
    }
    g_ramTop = top;
    log_info("RAM: %u KB (0x000000-0x%06X)", top / 1024, top - 1);
}

/*
 68000: load the ROM images of the RomPath_xxxxx / RomPath_xxxxxx entries. They must lie
 below the GP ROM; set_ram_size() ends the RAM at the first ROM, so the ROMs are read only.
 */
static void load_roms_68000(void)
{
    for (int idx = 0; idx < MAX_ROMS; idx++)
    {
        const char *romFile = g_config.roms[idx].path;
        const unsigned long start = g_config.roms[idx].start;
        const unsigned long size = g_config.roms[idx].size;
        if (romFile == NULL || romFile[0] == '\0' || size == 0)
            continue;
        if (start + size > MEM68000_ROM_START)
            exit_error("ROM %s (%06lX-%06lX) must end below the GP ROM (%06X)",
                       romFile, start, start + size - 1, MEM68000_ROM_START);
        FILE *file = fopen(romFile, "rb");
        if (file == NULL)
            exit_error("Unable to open %s", romFile);
        const size_t n = fread(g_ram + start, 1, size, file);
        fclose(file);
        log_info("Read %u bytes of ROM %s to %06lX.", (unsigned int)n, romFile, start);
    }
}

void load_roms()
{
    int i, fd;
    FILE *file;

    if (g_cpu68000)
    {
        load_rom_68000();
        load_roms_68000();
        return;
    }

    // Bankboot ROM
    if ((file = fopen(g_config.bankBootRom, "rb")) == NULL)
        exit_error("Unable to open %s", g_config.bankBootRom);

    if ((i = fread(g_rom, 1, 0x2000, file)) == -1)
        exit_error("Error reading %s", g_config.bankBootRom);

    log_debug("Read %d bytes from Bankboot image %s.", i, g_config.bankBootRom);
    fclose(file);

    for (int idx = 0; idx < MAX_ROMS; idx++)
    {
        const char *romFile = g_config.roms[idx].path;
        if (romFile != NULL)
        {
            if ((file = fopen(romFile, "rb")) == NULL)
                exit_error("Unable to open %s", romFile);

            if (g_config.roms[idx].start + g_config.roms[idx].size > MEM_SIZE)
                exit_error("ROM %s doesn't fit into the memory", romFile);
            if ((i = fread(g_ram + g_config.roms[idx].start, 1, g_config.roms[idx].size, file)) == -1)
                exit_error("Error reading %s", romFile);

            if ( g_config.roms[idx].start == 0x0E0000)
                g_start_gp_ram = g_config.roms[idx].start + g_config.roms[idx].size;

            log_debug("Read %d bytes of ROM image %s.", i, romFile);
            fclose(file);
        }
    }
}

void list(int start, int end)
{
    int i;
    int pc;
    char buf[1000];

    for (pc = start; pc < end;)
    {
        i = m68k_disassemble(buf, pc, M68K_CPU_TYPE_68000);
        printf("%x %s\n", pc, buf);
        pc += i;
    }
}

/*
 Interrupt level of the CPU: maximum of the requests of all sources
 (VSYNC: level 5 or 7 depending on the INT / NMI switches, FPGA timer: level 5).
 The interrupts are level triggered (M68K_EMULATE_INT_ACK), so the level is only
 passed to the CPU when it changes.
 */
int cpu_irq_ack(int level)
{
    /* The NMI (level 7) is edge triggered: one NMI per VSYNC, the request is taken back */
    if (level == 7 && g_vsyncIrqLevel == M68K_IRQ_7)
        g_vsyncIrqLevel = 0;
    return M68K_INT_ACK_AUTOVECTOR;     /* all NKC interrupts are autovectored */
}

static void irq_update(void)
{
    int level = g_vsyncIrqLevel;
    /* timer, SER (6551) and the PS/2 RAW mode share the level 5 interrupt like in the SoC */
    if ((fpga_timer_irq() || ser_irq() || key_irq()) && level < M68K_IRQ_5)
        level = M68K_IRQ_5;
    if (level != g_irqLevel)
    {
        m68k_set_irq(level);
        g_irqLevel = level;
    }
}

void cpu_instr_callback(int pc)
{
    int diff, diff2;

    gettimeofday(&akttime, NULL);
    diff = nkc_get_diff_micros(&oldtime, &akttime);
    diff2 = nkc_get_diff_micros(&oldtime2, &akttime);
    /* VSYNC interrupt (INT / NMI switches): not connected in the 68000 SoC */
    const bool vsyncIrq = g_config.setINT == TRUE && !g_cpu68000;
    if (diff >= 20000)
    {
        gdp64_set_vsync(1);
        //    gettimeofday(&akttime, NULL);
        gettimeofday(&oldtime, NULL);
        if(vsyncIrq && g_config.setNMI == TRUE && g_nmi == 0 ) {
            g_vsyncIrqLevel = M68K_IRQ_7;
            g_nmi = 1;
        }
        if(vsyncIrq && g_config.setNMI == FALSE) {
            g_vsyncIrqLevel = M68K_IRQ_5;
        }
    }
    else if (diff >= 1472 )        // 1472000 ns
    {
        gdp64_set_vsync(0);
        g_nmi = 0;
        if(vsyncIrq)
            g_vsyncIrqLevel = 0;
    }
    else    	            // As long as we are in the VSYNC period, the lower level interrupt is set
    {
        if(vsyncIrq && g_config.setNMI == FALSE)
            g_vsyncIrqLevel = M68K_IRQ_5;
    }

    if (!vsyncIrq)
        g_vsyncIrqLevel = 0;

    /* FPGA timer: 1 MHz time base from the host real time */
    const uint64_t now_us = (uint64_t)akttime.tv_sec * 1000000u + (uint64_t)akttime.tv_usec;
    fpga_timer_update(now_us);
    ser_poll(now_us);
    irq_update();

    // Process events but only every 10 ms
    if (diff2 >= 10000)
    {
        handle_event();
        gui_draw();
#ifndef GDP_COLOR
        col_draw();
#endif
        gettimeofday(&oldtime2, NULL);
    }
}

void toggle_trace()
{
    if( g_trace == 0)
        g_trace = 1;
    else
        g_trace = 0;
    return;
}

/* The main loop */
int main(int argc, char **argv)
{
    putchar('\n');
    puts("NDR-Klein-Computer 68K Simulator V0.9");
    puts("=====================================");
    puts("based on 68000 emulator 'Musashi'");
    puts("by Martin Merck");
    putchar('\n');
    fflush(stdout);
    g_bb.bb_enabled = true;

    readConfig("./config.yaml");
    spi_init(g_config.sdCard0, g_config.sdCard1);
    if (g_config.cpuType != CPU_TYPE_68008 && g_config.cpuType != CPU_TYPE_68000)
    {
        log_warn("Unknown CPUType %d, using 68008", g_config.cpuType);
        g_config.cpuType = CPU_TYPE_68008;
    }
    g_cpu68000 = (g_config.cpuType == CPU_TYPE_68000);
    log_info("CPU type %d (%s IO bus)", g_config.cpuType, g_cpu68000 ? "16 bit" : "8 bit");
    if (g_cpu68000)
        g_bb.bb_enabled = false;
    init_windows(true);

    cas_setFile(g_config.casFile);
    cent_setFile(g_config.listFile);
    promer_setFile(g_config.promFile);

    set_gp_rom_addr();
    load_roms();
    set_ram_size();

    // nkc
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);

    boot_reset();
    m68k_pulse_reset();
    cpu_pulse_reset();
    //nmi_device_reset();
    gettimeofday(&oldtime, NULL);
    gettimeofday(&oldtime2, NULL);
    gettimeofday(&akttime, NULL);

    struct timeval starttime;
    struct timeval endtime;

    struct timespec start;
    struct timespec end;
    long long simNanos = 0;
    long long realNanos = 0;

    struct timespec res;

    long long extraNanos = 0;

    clock_gettime( CLOCK_REALTIME, &start);
    while (true)
    {
        int slices;

        if (g_trace)
        {
            trace();
            //SDL_Delay(100);
        }

        //    m68k_execute(g_trace ? 1 : 1000); // execute 10,000 MC68000 instructions
        if (!g_gdp.isGuiScreen) // Stop Simulation if GUI screen
        {
            if( g_trace == true)
            {
                slices = m68k_execute(1); // execute 1 MC68000 instructions
            } else {
                slices = m68k_execute(10000); // execute 10,000 MC68000 cpu cylcles ()
            }

            long long motorolaNanos = (slices + g_extraSlice) * (1000 / g_config.cpuSpeed);
            g_extraSlice = 0;
            realNanos += motorolaNanos;
            clock_gettime( CLOCK_REALTIME, &end);
            long long elapsedNanos = nkc_get_diff_nanos(&start, &end);

            if(elapsedNanos > motorolaNanos)
            {
                extraNanos += elapsedNanos - motorolaNanos;
            }
            else
            {
                if(g_config.simSpeed != 0) {
                    long long sleepNanos = motorolaNanos - elapsedNanos - extraNanos;
                    if( sleepNanos < 0) {
                        extraNanos += sleepNanos;
                    } else {
                        nkc_sleep_nanos(sleepNanos);
                        extraNanos = 0;
                    }
                }
            }
            clock_gettime( CLOCK_REALTIME, &end);
            elapsedNanos = nkc_get_diff_nanos(&start, &end);
            clock_gettime( CLOCK_REALTIME, &start);
            simNanos += elapsedNanos;
        }
        else
        {
            cpu_instr_callback(0); /// but call callback to handle screen and events
        }

        if( simNanos > 10000000000 )
        {
            double speed = (double) realNanos / (double) simNanos;
            realNanos = 0;
            simNanos = 0;

            log_info("Simulated CPU Speed (MHz): %4.2lf",speed * g_config.cpuSpeed);
        }
    }
    return 0;
}
