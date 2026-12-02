/**************************************************************************************
 *   Original GDP64 code by Torsten Evers                                             *
 *   Copyright (C) 2007 by Torsten Evers                                              *
 *   tevers@onlinehome.de                                                             *
 *                                                                                    *
 *   Adaption for 68008 CPU by Martin Merck                                           *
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

/**
 * Emulates a GDP64 graphics card with a Thomson EF9366 graphics processor
 * it uses the SDL2 library for graphical output
 * since handling of key events is also done by SDL lib, KEY functions
 * reside in this file too
 */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <sys/time.h>
#include "ef9366charset.h"
#include "gdp64.h"
#ifdef GDP_COLOR
#include "gdp_color.h"
#include "gdp_font_fpga.h"
#endif
#include "log.h"
#include "util.h"
#include "config.h"
#include "m68k.h"

extern config g_config;

//extern void resetVsyncTimer();

// struct timeval g_oldtime;
// struct timeval g_akttime;

gdp64 g_gdp;
gdp64_gui_cursor g_gui_cursor;

WORD lineStyle[4] = {0xFFFF,  /* Line styles of EF9366 in hexadecimal representation, first a continous line */
                     0xCCCC,  /* Dotted (2 dots on, 2 dots off) */
                     0xF0F0,  /* Dashed (4 dots on, 4 dots off) */
                     0xFFCC}; /* Dotted-dashed (10 dots on, 2 dots off, 2 dots on, 2 dots off) */

/* global variables SDL */
const SDL_Color bg = {0x00, 0x00, 0x00, 0xFF};
const Uint32 bg32 = 0x000000FF;
const SDL_Color fg = {0x10, 0xA4, 0x13, 0xFF};
const Uint32 fg32 = 0x10A413FF;

/*
  Begin of all SDL related functions
*/
/* VRAM values for foreground / background pixels of the write page */
static BYTE pixFg(void)
{
#ifdef GDP_COLOR
    if (g_gdp.actualWritePage != GDP_GUI_PAGE)
        return g_gdpColor.mode ? gdp_color_fg() : (BYTE)(gdp_color_fg() << 4);
#endif
    return GDP_PIX_FG;
}

static BYTE pixBg(void)
{
#ifdef GDP_COLOR
    if (g_gdp.actualWritePage != GDP_GUI_PAGE)
        return g_gdpColor.mode ? gdp_color_bg() : (BYTE)(gdp_color_bg() << 4);
#endif
    return GDP_PIX_BG;
}

/* Highest line of the write page: 255, in the 256 color mode 511 (512x512 like the FPGA) */
static int gdp_ymax(void)
{
#ifdef GDP_COLOR
    if (g_gdpColor.mode && g_gdp.actualWritePage != GDP_GUI_PAGE)
        return GDP_VRAM_LINES - 1;
#endif
    return GDP_Y_RES - 1;
}
#define YMAX gdp_ymax()

/*
 x, y in screen coordinates (y = 0 is the top line, YMAX - y is the GDP line).
 wrPixel: true = foreground (write pen / set character pixel), false = background.
 */
void DrawPixel(int x, int y, bool wrPixel)
{
    const int ymax = YMAX;
    if (x < 0 || x > 511)
        return; /* Pen is outside of the screen */
    if (y < 0 || y > ymax)
        return; /* same in y direction */
    // XOR mode active when (1.) Draw-pen is selected and (2.) XOR_EN bit is set
    const bool xor_en = (((g_gdp.regs.seite & 0x01)!=0) && ((g_gdp.regs.ctrl1 & 0x02)!=0));
    BYTE *p = &g_gdp.vram[g_gdp.actualWritePage][(ymax - y) * GDP_X_RES + x];
    const BYTE color = wrPixel ? pixFg() : pixBg();

#ifdef GDP_COLOR
    /* like the FPGA: XOR only for foreground pixels, background is always written */
    if (xor_en && wrPixel)
#else
    if (xor_en)
#endif
        *p ^= color;
    else
        *p = color;
    g_gdp.contentChanged = 1;
}

/* Pixel in a gap of the line style: the FPGA doesn't write it */
#ifdef GDP_COLOR
#define DrawGap(x, y, inv)
#else
#define DrawGap(x, y, inv) DrawPixel(x, y, inv)
#endif

/* 4x4 block: symbol 0x81 of the GDP936X font ROM */
static const unsigned char block4x4[5] = {0xF0, 0xF0, 0xF0, 0xF0, 0x00};

#ifdef GDP_COLOR
/* Character RAM of the GDP936X: page 0 standard set, page 1 user set (GDP register 14).
   Initialised once like the FPGA RAM (the content survives a reset). */
static unsigned char g_font[2 * GDP_FONT_PAGE_SIZE];
#endif

/*
 Draws a 5x8 symbol at the pen position like gdp_character.vhd:
 column pass j (0..5*xSize-1) and row step k (0..8*ySize-1), bit 7 is the bottom row.
   normal:  x = penX + j (+ k if tilted), y = penY + k
   rotated: x = penX - k,                y = penY + j (+ k if tilted)
 The pen position advances by advance * xSize (rotated: advance * ySize in y),
 also when the pen is up. With background (color build: CTRL2 bit 5 and write pen) the whole
 advance width is written (6 columns, 4x4 block: 4), the columns behind the glyph are empty.
 */
#ifdef GDP_COLOR
static int glyph_bit(const unsigned char glyph[5], int c, int r)
{
    if (c < 0 || c > 4 || r < 0 || r > 7)
        return 0;
    return (glyph[c] >> (7 - r)) & 1;
}

/*
 Pixel of a scaled glyph with smoothing like gdp_character.vhd (GDP reg 15 bit 1): an empty
 glyph pixel (c,r) gets a rounded corner if the two neighbours at this corner are set and the
 diagonal neighbour is empty. Filled are the sub-pixels (sx,sy) with the centre in the triangle
 u + v < 1 (u,v: distance to the corner in glyph pixels). r = 0 is the bottom row (bit 7).
 Like the FPGA without multiplication per pixel: a = (2*sx+1)*ySize and b = (2*sy+1)*xSize are
 accumulators of the sub-pixel counters (acc_a / acc_b), n = 2*xSize*ySize (n_reg).
 */
static bool smooth_pixel(const unsigned char glyph[5], int c, int r, int a, int b, int n)
{
    if (glyph_bit(glyph, c, r))
        return true;
    const int l = glyph_bit(glyph, c - 1, r), rt = glyph_bit(glyph, c + 1, r);
    const int d = glyph_bit(glyph, c, r - 1), u = glyph_bit(glyph, c, r + 1);
    if (l && d && !glyph_bit(glyph, c - 1, r - 1) && a + b < n)
        return true;
    if (rt && d && !glyph_bit(glyph, c + 1, r - 1) && b < a)
        return true;
    if (l && u && !glyph_bit(glyph, c - 1, r + 1) && a < b)
        return true;
    return rt && u && !glyph_bit(glyph, c + 1, r + 1) && a + b > n;
}
#endif

static void DrawGlyph(const unsigned char glyph[5], int advance, bool noSmooth)
{
    (void)noSmooth;     /* mono build: no smoothing */
    int xSize = (g_gdp.regs.csize & 0xF0) >> 4;
    int ySize = (g_gdp.regs.csize & 0x0F);
    if (xSize == 0)
        xSize = 16;
    if (ySize == 0)
        ySize = 16;
    const bool tilted = (g_gdp.regs.ctrl2 & 4) != 0;
    const bool rotated = (g_gdp.regs.ctrl2 & 8) != 0;

    if (g_gdp.regs.ctrl1 & 1) /* is Pen down? else just calculate new coordinates */
    {
        /* is pen in writing or deleting mode? */
        const bool pen = (g_gdp.regs.ctrl1 & 2) != 0;
#ifdef GDP_COLOR
        /* CTRL2 bit 5 with write pen: also the background of the character cell */
        const bool withBg = ((g_gdp.regs.ctrl2 & 0x20) != 0) && pen;
        /* the emulator GUI page is drawn without smoothing */
        /* like gdp_character.vhd: only with both scales >= 2 (with one scale 1 the two half
           corners of a junction pixel, e.g. the centre of M / W, would fill it completely) */
        const bool smooth = g_gdpColor.smooth && !noSmooth && xSize >= 2 && ySize >= 2 &&
                            g_gdp.actualWritePage != GDP_GUI_PAGE;
#else
        const bool withBg = false;
#endif
#ifdef GDP_COLOR
        const int n = 2 * xSize * ySize;    /* n_reg */
        int a = 0;                          /* acc_a = (2*sx+1)*ySize */
#endif
        const int columns = withBg ? advance : 5;
        for (int j = 0; j < columns * xSize; j++)
        {
#ifdef GDP_COLOR
            a = (j % xSize == 0) ? ySize : a + 2 * ySize;
            int b = 0;                      /* acc_b = (2*sy+1)*xSize */
#endif
            for (int k = 0; k < 8 * ySize; k++)
            {
#ifdef GDP_COLOR
                b = (k % ySize == 0) ? xSize : b + 2 * xSize;
                const bool isSet = smooth ? smooth_pixel(glyph, j / xSize, k / ySize, a, b, n)
                                          : glyph_bit(glyph, j / xSize, k / ySize) != 0;
#else
                const bool isSet = (glyph[j / xSize] & (0x80 >> (k / ySize))) != 0;
#endif
                if (!isSet && !withBg)
                    continue;
                const int shift = tilted ? k : 0;
                const int x = rotated ? g_gdp.regs.penX - k : g_gdp.regs.penX + j + shift;
                const int y = rotated ? g_gdp.regs.penY + j + shift : g_gdp.regs.penY + k;
                DrawPixel(x, YMAX - y, withBg ? isSet : pen);
            }
        }
    }
    // Now correct penX and penY
    if (rotated)
        g_gdp.regs.penY += advance * ySize;
    else
        g_gdp.regs.penX += advance * xSize;
}

#ifdef GDP_COLOR
/* Symbol from the character RAM, page selected by CTRL2 bit 4 (the emulator GUI uses page 0) */
static void DrawSymbol(unsigned char symbol, int advance)
{
    const bool user = (g_gdp.regs.ctrl2 & 0x10) && g_gdp.actualWritePage != GDP_GUI_PAGE;
    const int page = user ? GDP_FONT_PAGE_SIZE : 0;
    const int base = (symbol - 0x20) * 5;
    unsigned char glyph[5];
    for (int col = 0; col < 5; col++)
        glyph[col] = g_font[page + ((base + col) & (GDP_FONT_PAGE_SIZE - 1))];
    DrawGlyph(glyph, advance, symbol == 0x7F);  /* the raster symbol 0x7F is never smoothed */
}
#endif

void DrawChar(unsigned char c)
{
    unsigned char c_off = c - ' '; /* calulate down to array base */
    if (c_off > 96)
        return;          /* wasn't an ASCII character or block */
#ifdef GDP_COLOR
    DrawSymbol(c, 6);    // char width + 1
#else
    DrawGlyph(charset[c_off], 6, true);  // char width + 1
#endif
}

void DrawBlock()
{
#ifdef GDP_COLOR
    DrawSymbol(0x81, 4); /* the 4x4 block is symbol 0x81 of the character RAM */
#else
    DrawGlyph(block4x4, 4, true);
#endif
}

#ifdef GDP_COLOR
/* GDP register 14: write to the user character set at X, then X (bits 8..0) + 1 */
void gdp64_p7E_out(BYTE b)
{
    const int x = g_gdp.regs.penX;
    g_font[GDP_FONT_PAGE_SIZE + (x & (GDP_FONT_PAGE_SIZE - 1))] = b;
    g_gdp.regs.penX = (short)((x & ~(GDP_FONT_PAGE_SIZE - 1)) | ((x + 1) & (GDP_FONT_PAGE_SIZE - 1)));
}
#endif

/*
 Draws a horizontal Line from x1,y to x2,y
 */
void DrawHLine(int x1, int y, int x2)
{
    /* which line style do we use? */
    WORD style = lineStyle[(g_gdp.regs.ctrl2 & 3)];
    g_gdp.regs.penX = x2; /* adjust X coordinate even if pen is up */
    /* should wie exchange x values? */
    if (x2 < x1)
    {
        int h = x1;
        x1 = x2;
        x2 = h; /* triangular exchange */
    }
    WORD bit = 0x8000;   /* bit mask for line style */
    if (g_gdp.regs.ctrl1 & 1) /* is pen up? */
    {
        /* is pen in writing or deleting mode? */
        const bool pen = (g_gdp.regs.ctrl1 & 2) != 0;
        const bool inv = !pen;
        for (; x1 <= x2; x1++)
        {
            if (style & bit)
                DrawPixel(x1, y, pen);
            else
                DrawGap(x1, y, inv);
            bit = (bit >> 1);
            if (bit == 0)
                bit = 0x8000;
        }
    }
}

/*
 Draws a vertical Line from x,y1 to x,y2
 */
void DrawVLine(int x, int y1, int y2)
{
    /* which line style do we use? */
    WORD style = lineStyle[(g_gdp.regs.ctrl2 & 3)];
    g_gdp.regs.penY = YMAX - y2; /* adjust Y coordinate even if pen is up */
    /* should wie exchange x values? */
    if (y2 < y1)
    {
        int h = y1;
        y1 = y2;
        y2 = h; /* triangular exchange */
    }
    WORD bit = 0x8000;   /* bit mask for line style */
    if (g_gdp.regs.ctrl1 & 1) /* is pen up? */
    {
        /* is pen in writing or deleting mode? */
        const bool pen = (g_gdp.regs.ctrl1 & 2) != 0;
        const bool inv = !pen;
        for (; y1 <= y2; y1++)
        {
            if (style & bit)
                DrawPixel(x, y1, pen);
            else
                DrawGap(x, y1, inv);
            bit = (bit >> 1);
            if (bit == 0)
                bit = 0x8000;
        }
    }
}

/*
 Draws a Line from x1,y1 to x2,y2 using the bresenham algorithm
 adopted from an implementation of
 */
void DrawLine(int x1, int y1, int x2, int y2)
{
    /* which line style do we use? */
    WORD style = lineStyle[(g_gdp.regs.ctrl2 & 3)];
    /* adjust coordinates, even if pen is up */
    // g_gdp.regs.penY=255-y2;
    // g_gdp.regs.penX=x2;

    /* should wie exchange x values? */
    if (x2 < x1)
    {
        int h = y1;
        y1 = y2;
        y2 = h; /* triangular exchange */
        h = x1;
        x1 = x2;
        x2 = h;
    }
    WORD bit = 0x8000;   /* bit mask for line style */
    if (g_gdp.regs.ctrl1 & 1) /* is pen up? */
    {
        /* is pen in writing or deleting mode? */
        const bool pen = (g_gdp.regs.ctrl1 & 2) != 0;
        const bool inv = !pen;
        /* now start bresenham */
        int dx = abs(x2 - x1);
        int dy = abs(y2 - y1);
        int inc_dec = ((y2 >= y1) ? 1 : -1);

        if (dx > dy)
        {
            int two_dy = (2 * dy);
            int two_dy_dx = (2 * (dy - dx));
            int p = ((2 * dy) - dx);

            int x = x1;
            int y = y1;

            if (style & bit)
                DrawPixel(x, y, pen);
            else
                DrawGap(x, y, inv);
            bit = (bit >> 1);
            if (bit == 0)
                bit = 0x8000;

            while (x < x2)
            {
                x++;

                if (p < 0)
                    p += two_dy;

                else
                {
                    y += inc_dec;
                    p += two_dy_dx;
                }

                if (style & bit)
                    DrawPixel(x, y, pen);
                else
                    DrawGap(x, y, inv);
                bit = (bit >> 1);
                if (bit == 0)
                    bit = 0x8000;
            }
        }
        else
        {
            int two_dx = (2 * dx);
            int two_dx_dy = (2 * (dx - dy));
            int p = ((2 * dx) - dy);

            int x = x1;
            int y = y1;

            if (style & bit)
                DrawPixel(x, y, pen);
            else
                DrawGap(x, y, inv);
            bit = (bit >> 1);
            if (bit == 0)
                bit = 0x8000;

            while (y != y2)
            {
                y += inc_dec;

                if (p < 0)
                    p += two_dx;

                else
                {
                    x++;
                    p += two_dx_dy;
                }

                if (style & bit)
                    DrawPixel(x, y, pen);
                else
                    DrawGap(x, y, inv);
                bit = (bit >> 1);
                if (bit == 0)
                    bit = 0x8000;
            }
        }
    }
}

void clearScreen()
{
    /* fills the write page with the background color */
    memset(g_gdp.vram[g_gdp.actualWritePage], pixBg(), GDP_X_RES * (YMAX + 1));
    g_gdp.contentChanged = 1;
}

void fillScreen()
{
    /* fills the write page with the foreground color */
    memset(g_gdp.vram[g_gdp.actualWritePage], pixFg(), GDP_X_RES * (YMAX + 1));
    g_gdp.contentChanged = 1;
}

/*
 Begin of I/O functions for port 0x60 and 0x70-0x7F
*/

BYTE gdp64_p60_in()
{
    return g_gdp.regs.seite;
}

void gdp64_p60_out(BYTE b)
{
//    if(g_gdp.isGuiScreen)
//        return;
    g_gdp.actualReadPage = (b & 0x30) >> 4;
    g_gdp.actualWritePage = (b & 0xC0) >> 6;
    if (g_gdp.regs.seite != b)
    {
        g_gdp.contentChanged = 1;
    }
    g_gdp.regs.seite = b;
}

BYTE gdp64_p61_in()
{
    return 0;   // Should be DMA Register
}

void gdp64_p61_out(BYTE b)
{
//    if(g_gdp.isGuiScreen)
//        return;
    if (g_gdp.regs.scroll != b)
    {
        g_gdp.contentChanged = 1;

    }
    g_gdp.regs.scroll = b;
}

BYTE gdp64_p70_in()
{
    /* read status register of EF9366
     * meanings of the bits:
     * bit 0: status of lightpen sequence 1 means that a sequence just ended
     * bit 1: vertical sync signal, 1 means it's vertical sync time
     * bit 2: ready status, 0 means no command my be given, 1 means ready
     * bit 3: position of the writing pen, 1 means out of the screen borders
     * bit 4: lightpen sequence IRQ
     * bit 5: vertical sync IRQ
     * bit 6: ready sigbal IRQ
     * bit 7: ORed bits 4-7
     */
    // Calculate state of 20ms vsync signal (VB)
    // VB is active for 1.472 milliseconds on each frame
    // We get the nanoseconds of the clock and calculate how many nsec have
    // passed since the start of the frame. During the first 1472000 nano seconds
    // we assert the VB signal.

    // struct timespec ts;
    // timespec_get(&ts, TIME_UTC);
    // long nsec = ts.tv_nsec - (ts.tv_nsec / 20000000) * 20000000;
    // if (nsec < 1472000)
    //     return (g_gdp.regs.status | 0x02);
    // else
    return g_gdp.regs.status;
}

void gdp64_p70_out(BYTE b)
{
    // if(b < 0x20 )
    //     log_info("GDP64: Write to port 0x70: %x", b);
    Uint32 pen;
    g_gdp.regs.status = (g_gdp.regs.status & 0xFB);
    /* accept commands for the EF9366 and call the SDL implementations for them */
    if (b >= 0x20 && b <= 0x7F) /* was an ASCII character */
    {
        DrawChar(b);
        g_gdp.regs.status = (g_gdp.regs.status | 4);
        return;
    }
    /* short vector command? */
    if (b >= 128)
    {
        signed char dirMul[][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {0, -1}, {1, -1}, {-1, 0}, {-1, -1}};
        BYTE dx = (b & 0x60) >> 5;
        BYTE dy = ((b & 0x18) >> 3);
        BYTE dir = (b & 7);
        int i;
        if (g_gdp.regs.ctrl1 & 2)
            pen = fg32;
        else
            pen = bg32;

        DrawLine(g_gdp.regs.penX, YMAX - g_gdp.regs.penY, g_gdp.regs.penX + dx * dirMul[dir][0], YMAX - (g_gdp.regs.penY + dy * dirMul[dir][1]));
        g_gdp.contentChanged = 1;
        g_gdp.regs.penX = g_gdp.regs.penX + dx * dirMul[dir][0];
        g_gdp.regs.penY = g_gdp.regs.penY + dy * dirMul[dir][1];
        g_gdp.regs.status = g_gdp.regs.status | 4;
        return;
    }
    /* must be a GDP command */
    switch (b)
    {
    case 0: /* pen selection */
        g_gdp.regs.ctrl1 = (g_gdp.regs.ctrl1 | 2);
        break;

    case 1: /* eraser selection */
        g_gdp.regs.ctrl1 = (g_gdp.regs.ctrl1 & 0xFD);
        break;

    case 2: /* pen down */
        g_gdp.regs.ctrl1 = (g_gdp.regs.ctrl1 | 1);
        break;

    case 3: /* pen up */
        g_gdp.regs.ctrl1 = (g_gdp.regs.ctrl1 & 0xFE);
        break;

    case 4: /* clear screen */
        clearScreen();
        break;

    case 5: /* set X and Y registers to 0 */
        g_gdp.regs.penX = 0;
        g_gdp.regs.penY = 0;
        break;

    case 6: /* clear screen and reset coordinates */
        clearScreen();
        g_gdp.regs.penX = 0;
        g_gdp.regs.penY = 0;
        break;

    case 7: /* clear screen, set CSIZE to 1, other registers to 0 */
        clearScreen();
        g_gdp.regs.penX = 0;
        g_gdp.regs.penY = 0;
        g_gdp.regs.csize = 0x11;
        g_gdp.regs.ctrl1 = 0;
        g_gdp.regs.status = 4;
        break;

    case 10: /* block drawing 5x8 */
        DrawChar(128);
        break;

    case 11: /* block drawing 4x4 */
        DrawBlock();
        break;

    case 12: /* screen scanning */
        if ( (g_gdp.regs.ctrl1 & 2) != 0 )
            fillScreen();
        else
            clearScreen();
        break;

    case 13: /* set X to 0 */
        g_gdp.regs.penX = 0;
        break;

    case 14: /* set Y to 0 */
    log_info("==== STATRT ERASE  ===== GDP64: Set Y to 0");
        g_gdp.regs.penY = 0;
        break;

    case 16: /* draw horizontal line in positive x direction */
        DrawHLine(g_gdp.regs.penX, YMAX - g_gdp.regs.penY, g_gdp.regs.penX + g_gdp.regs.deltax);
        g_gdp.contentChanged = 1;
        break;

    case 17: /* draw line in positive x and y direction */
        if (g_gdp.regs.ctrl1 & 2)
            pen = fg32;
        else
            pen = bg32;

        DrawLine(g_gdp.regs.penX, YMAX - g_gdp.regs.penY, g_gdp.regs.penX + g_gdp.regs.deltax, YMAX - (g_gdp.regs.penY + g_gdp.regs.deltay));
        g_gdp.contentChanged = 1;
        g_gdp.regs.penX = g_gdp.regs.penX + g_gdp.regs.deltax;
        g_gdp.regs.penY = g_gdp.regs.penY + g_gdp.regs.deltay;
        break;

    case 18: /* draw vertical line in positive y direction */
        DrawVLine(g_gdp.regs.penX, YMAX - g_gdp.regs.penY, YMAX - (g_gdp.regs.penY + g_gdp.regs.deltay));
        g_gdp.contentChanged = 1;
        break;

    case 19: /* draw line in negative x and positive y direction */
        if (g_gdp.regs.ctrl1 & 2)
            pen = fg32;
        else
            pen = bg32;

        DrawLine(g_gdp.regs.penX, YMAX - g_gdp.regs.penY, g_gdp.regs.penX - g_gdp.regs.deltax, YMAX - (g_gdp.regs.penY + g_gdp.regs.deltay));
        g_gdp.contentChanged = 1;
        g_gdp.regs.penX = g_gdp.regs.penX - g_gdp.regs.deltax;
        g_gdp.regs.penY = g_gdp.regs.penY + g_gdp.regs.deltay;
        break;

    case 20: /* draw vertical line in negative y direction */
        DrawVLine(g_gdp.regs.penX, YMAX - g_gdp.regs.penY, YMAX - (g_gdp.regs.penY - g_gdp.regs.deltay));
        g_gdp.contentChanged = 1;
        break;

    case 21: /* draw line in positive x and negative y direction */
        if (g_gdp.regs.ctrl1 & 2)
            pen = fg32;
        else
            pen = bg32;

        DrawLine(g_gdp.regs.penX, YMAX - g_gdp.regs.penY, g_gdp.regs.penX + g_gdp.regs.deltax, YMAX - (g_gdp.regs.penY - g_gdp.regs.deltay));
        g_gdp.contentChanged = 1;
        g_gdp.regs.penX = g_gdp.regs.penX + g_gdp.regs.deltax;
        g_gdp.regs.penY = g_gdp.regs.penY - g_gdp.regs.deltay;
        break;

    case 22: /* draw horizontal line in negative x direction */
        DrawHLine(g_gdp.regs.penX, YMAX - g_gdp.regs.penY, g_gdp.regs.penX - g_gdp.regs.deltax);
        g_gdp.contentChanged = 1;
        break;

    case 23: /* draw line in negative x and positive y direction */
        if (g_gdp.regs.ctrl1 & 2)
            pen = fg32;
        else
            pen = bg32;

        DrawLine(g_gdp.regs.penX, YMAX - g_gdp.regs.penY, g_gdp.regs.penX - g_gdp.regs.deltax, YMAX - (g_gdp.regs.penY - g_gdp.regs.deltay));
        g_gdp.contentChanged = 1;
        g_gdp.regs.penX = g_gdp.regs.penX - g_gdp.regs.deltax;
        g_gdp.regs.penY = g_gdp.regs.penY - g_gdp.regs.deltay;
        break;

    default: /* unimplemented command, do nothing and return */
        break;
    }
    g_gdp.regs.status = (g_gdp.regs.status | 4);
    return;
}

BYTE gdp64_p71_in()
{
    /* read CTRL1 register of EF9366
     * meanings of the bits:
     * bit 0: pen position, 1=down, 0=up
     * bit 1: pen mode, 1=writing, 0=deleting
     * bit 2: writing on the screen, BLK is always 1, no video signal output
     * bit 3: screen window closed, writing position cannot leave screen
     * bit 4: enable IRQs for lightpens
     * bit 5: enable IRQs for vertical sync
     * bit 6: enables IRQs for GDP64 ready signal
     * bit 7: n/a
     */
    return g_gdp.regs.ctrl1;
}

void gdp64_p71_out(BYTE b)
{
    /* accept values for CTRL1 register of the EF9366 */
    g_gdp.regs.ctrl1 = b;
    return;
}

BYTE gdp64_p72_in()
{
    /* read CTRL2 register of EF9366
     * meanings of the bits:
     * bit 0: type of vectors, LSB
     * bit 1: type of vectors, MSB
     * bit 2: 1=tilted character
     * bit 3: 1=character on vertical axis
     * bit 4: n/a
     * bit 5: n/a
     * bit 6: n/a
     * bit 7: n/a
     */
    return g_gdp.regs.ctrl2;
}

void gdp64_p72_out(BYTE b)
{
    /* accept values for CTRL2 register of the EF9366 */
    g_gdp.regs.ctrl2 = b;
    return;
}

void gdp64_p72_out_word( int b )
{
    /* accept values for CTRL2 and CSIZE registers of the EF9366 */
    /* This is used mainly in a clr.w instruction in GP 6.xx     */
    BYTE msb = (b & 0xFF00) >> 8;
    gdp64_p72_out(msb);
    BYTE lsb = b & 0xFF;
    gdp64_p73_out(lsb);
    return;
}

BYTE gdp64_p73_in()
{
    /* read CSIZE register of EF9366 */
    return g_gdp.regs.csize;
}

void gdp64_p73_out(BYTE b)
{
    /* set CSIZE register of EF9366 */
    g_gdp.regs.csize = b;
}

BYTE gdp64_p75_in()
{
    /* read DELTAX register of EF9366 */
    return g_gdp.regs.deltax;
}

void gdp64_p75_out(BYTE b)
{
    /* set DELTAX register of EF9366 */
//    log_debug("Set DELTAX to %d\n", b);
    g_gdp.regs.deltax = b;
}

BYTE gdp64_p77_in()
{
    /* read DELTAY register of EF9366 */
    return g_gdp.regs.deltay;
}

void gdp64_p77_out(BYTE b)
{
    /* set DELTAY register of EF9366 */
//    log_debug("Set DELTAY to %d\n", b);
    g_gdp.regs.deltay = b;
}

BYTE gdp64_p78_in()
{
    /* read X MSB register of EF9366 */
    return (BYTE)((g_gdp.regs.penX & 0xFF00) >> 8); /* most significant 8 bits */
}

int gdp64_p78_in_word()
{
    /* read penX register of EF9366 as word */
    return g_gdp.regs.penX;
}

void gdp64_p78_out(BYTE b)
{
    /* set X MSB register of EF9366 */
//    log_debug("Set X MSB to %d", b);
    g_gdp.regs.penX = (((int)b) << 8) | (g_gdp.regs.penX & 0xFF);
}

void gdp64_p78_out_word(int b)
{
    g_gdp.regs.penX = b & 0xFFFF;
}

BYTE gdp64_p79_in()
{
    /* read X LSB register of EF9366 */
    return (BYTE)(g_gdp.regs.penX & 0xFF);
}

void gdp64_p79_out(BYTE b)
{
    /* set X LSB register of EF9366 */
//    log_debug("Set X LSB to %d", b);
    g_gdp.regs.penX = ((int)b) | (g_gdp.regs.penX & 0xFF00);
}

BYTE gdp64_p7A_in()
{
    /* read Y MSB register of EF9366 */
    return (BYTE)((g_gdp.regs.penY & 0xFF00) >> 8); /* most significant 8 bits */
}

int gdp64_p7A_in_word()
{
    /* read penY register of EF9366 as word */
    return g_gdp.regs.penY;
}

void gdp64_p7A_out(BYTE b)
{
    /* set Y MSB register of EF9366 */
//    log_debug("Set Y MSB to %d", b);
    g_gdp.regs.penY = (((short)b) << 8) | (g_gdp.regs.penY & 0xFF);
}

void gdp64_p7A_out_word(int b)
{
    g_gdp.regs.penY = b & 0xFFFF;
}

BYTE gdp64_p7B_in()
{
    /* read Y LSB register of EF9366 */
    return (BYTE)(g_gdp.regs.penY & 0xFF);
}

void gdp64_p7B_out(BYTE b)
{
    /* set Y LSB register of EF9366 */
//    log_debug("Set Y LSB to %d", b);
    g_gdp.regs.penY = ((short)b) | (g_gdp.regs.penY & 0xFF00);
}

void gdp64_save_regs()
{
    g_gdp.save_regs.status = g_gdp.regs.status;
    g_gdp.save_regs.ctrl1  = g_gdp.regs.ctrl1;
    g_gdp.save_regs.ctrl2  = g_gdp.regs.ctrl2;
    g_gdp.save_regs.csize  = g_gdp.regs.csize;
    g_gdp.save_regs.penX   = g_gdp.regs.penX;
    g_gdp.save_regs.penY   = g_gdp.regs.penY;
    g_gdp.save_regs.deltax = g_gdp.regs.deltax;
    g_gdp.save_regs.deltay = g_gdp.regs.deltay;
    g_gdp.save_regs.seite  = g_gdp.regs.seite;
}

void gdp64_restore_regs()
{
    g_gdp.regs.status = g_gdp.save_regs.status;
    g_gdp.regs.ctrl1  = g_gdp.save_regs.ctrl1;
    g_gdp.regs.ctrl2  = g_gdp.save_regs.ctrl2;
    g_gdp.regs.csize  = g_gdp.save_regs.csize;
    g_gdp.regs.penX   = g_gdp.save_regs.penX;
    g_gdp.regs.penY   = g_gdp.save_regs.penY;
    g_gdp.regs.deltax = g_gdp.save_regs.deltax;
    g_gdp.regs.deltay = g_gdp.save_regs.deltay;
    g_gdp.regs.seite  = g_gdp.save_regs.seite;

    g_gdp.actualReadPage = (g_gdp.regs.seite & 0x30) >> 4;
    g_gdp.actualWritePage = (g_gdp.regs.seite & 0xC0) >> 6;
}

void gdp64_gui_draw_string(int x, int y, int size, const char * str)
{
    g_gdp.isGuiScreen = true;

    g_gdp.actualWritePage = 4;
    g_gdp.actualReadPage = 4;
    g_gdp.regs.penX = x;
    g_gdp.regs.penY = y;
    g_gdp.regs.csize = size;

    int  i=0;
    while(str[i] != 0x0)
    {
        int cur_x = g_gdp.regs.penX;
        int cur_y = g_gdp.regs.penY;
        char ch = str[i];
        if(ch >= 0x20 && ch <= 0x7F) {
            // Set Erapen
            g_gdp.regs.ctrl1 &= 0b11111101;
            DrawChar(128);              // Draw Block to erase background
            // Set Pen
            g_gdp.regs.penX = cur_x;
            g_gdp.regs.penY = cur_y;
            g_gdp.regs.ctrl1 |= 0b00000010;
            DrawChar(str[i]);           // Draw Character
        }
        if(ch == 0x0a )
        {
            int ysize = (size & 0x0f) * 10;
            g_gdp.regs.penX = x;
            g_gdp.regs.penY -= ysize;
        }
        i++;
    }
}

void gdp64_umrande(int x, int y, int size, int len)
{
    int dx = ((size & 0xF0) >> 4) * len * 6 + 2;
    int dy = (size & 0x0F) * 8 + 3;
    int my_x = x-2;
    int my_y = 255 - (y - 2);
    DrawLine(my_x, my_y, my_x+dx, my_y);
    DrawLine(my_x+dx, my_y, my_x+dx, my_y-dy);
    DrawLine(my_x+dx, my_y-dy, my_x, my_y-dy);
    DrawLine(my_x, my_y-dy, my_x, my_y);
    DrawChar(128);
    g_gui_cursor.isVisible = true;
    g_gui_cursor.isOff = false;
    g_gui_cursor.csize = size;
}

void gdp64_gui_input_string(int x, int y, int size, int len, char * str)
{
    g_gdp.actualWritePage = 4;
    g_gdp.actualReadPage = 4;
    g_gdp.regs.penX = x;
    g_gdp.regs.penY = y;
    g_gdp.regs.csize = size;

    int i = 0;
    if(str != 0)
    {
        int ch = (int) str[0];
        while (ch >= 0x20 && ch <= 0x7F && i < (len-1))
        {
            DrawChar(ch);
            ch = (int) str[++i];
        }
        g_gui_cursor.x = g_gdp.regs.penX;
        g_gui_cursor.y = g_gdp.regs.penY;
    }
    gdp64_umrande (x, y, size, len);
}

void gdp64_gui_blink_cursor()
{
    if( g_gdp.isGuiScreen && g_gui_cursor.isVisible )
    {
        if( g_gui_cursor.counter >= 13) {
            if( ! g_gui_cursor.isOff )
            {
                g_gdp.regs.penX = g_gui_cursor.x;
                g_gdp.regs.penY = g_gui_cursor.y;
                g_gdp.regs.csize = g_gui_cursor.csize;
                g_gdp.regs.ctrl1 &= 0b11111101; // Set Erapen
                DrawChar(128);              // Erase cursor block
                g_gdp.regs.ctrl1 |= 0b00000010;
                g_gui_cursor.isOff = true;
            }
            else {
                // Set Pen
                g_gdp.regs.penX = g_gui_cursor.x;
                g_gdp.regs.penY = g_gui_cursor.y;
                g_gdp.regs.csize = g_gui_cursor.csize;
                DrawChar(128);              // Draw cursor block
                g_gui_cursor.isOff = false;
            }
            g_gui_cursor.counter = 0;
        }
        else
        {
            g_gui_cursor.counter++;
        }

    }
}

int gdp64_init()
{
    int rendererFlags = SDL_RENDERER_SOFTWARE;
//    int rendererFlags = SDL_RENDERER_ACCELERATED;

    g_gdp.xmag = g_config.gdp64XMag;
    g_gdp.ymag = g_config.gdp64YMag;

    g_gdp.window = SDL_CreateWindow("GDP64 graphics output for NKC 68k",
                                    200,
                                    100,
                                    512 * g_gdp.xmag, 256 * g_gdp.ymag,
                                    SDL_SWSURFACE);
    g_gdp.renderer = SDL_CreateRenderer(g_gdp.window, -1, rendererFlags);
    SDL_WarpMouseInWindow(g_gdp.window, g_gdp.xmag*GDP_X_RES/2, g_gdp.ymag*GDP_Y_RES/2);/*sets mouse position to 50, 50 relative to the window */
    if (g_gdp.window == NULL)
    {
        log_error("Can't set video mode: %s", SDL_GetError());
        exit(1);
    }

    /* The pages live in g_gdp.vram; the displayed page is converted into this texture */
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
    g_gdp.texture = SDL_CreateTexture(g_gdp.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                      GDP_X_RES, GDP_VRAM_LINES);
    if (g_gdp.texture == NULL)
    {
        log_error("Can't create texture for EF9366. SDL-Error:%s\n", SDL_GetError());
        exit(2);
    }

#ifdef GDP_COLOR
    gdp_color_init();
    memcpy(g_font, gdp_font_fpga_init, sizeof(g_font));
#endif
    return SDL_GetWindowID(g_gdp.window);
}

void gdp64_reset()
{
    g_gdp.regs.status = 0x04;       /* status of the gdp, here initialized with b00000100 */
    g_gdp.regs.ctrl1 = 0x00;        /* CTRL1 register */
    g_gdp.regs.ctrl2 = 0x00;        /* CTRL2 register */
    g_gdp.regs.penX = 0;            /* Pen X and Y position */
    g_gdp.regs.penY = 0;
    g_gdp.regs.csize = 0x11;        /* CSIZE register */
    g_gdp.regs.deltax = 0x00;       /* DELTAX register */
    g_gdp.regs.deltay = 0x00;       /* DELTAY register */
    g_gdp.regs.seite = 0;           /* PAGE register */
    g_gdp.regs.scroll = 0;          /* HARD-SCROLL register */
    g_gdp.actualWritePage = 0;      /* on which page do we write at the moment? */
    g_gdp.actualReadPage = 0;       /* which page is shown at the moment? */
    g_gdp.contentChanged = 0;       /* something new written? */
    g_gdp.isGuiScreen = false;
#ifdef GDP_COLOR
    gdp_color_reset();
#endif
    clearScreen();
}

void gdp64_clear_screen()
{
    clearScreen();
}

/*
 Converts a page into an ARGB8888 image of 512 x lines (top line first), returns the lines:
 256, in the 256 color mode 512 (argb must hold GDP_X_RES * GDP_VRAM_LINES pixels).
 Hardscroll: the display is shifted by (scroll & 0xFE) lines like gdp_video.vhd, wrapping
 at 256 lines (256 color mode: at 512 lines, i.e. the whole page).
 Color build: 16 colors: the upper nibble of a pixel is the CLUT index, 256 colors: the whole
 byte. The GUI page is always shown in the monochrome colors.
 */
int gdp64_render(int page, BYTE scroll, Uint32 *argb)
{
    const unsigned int shift = scroll & 0xFE;
    const Uint32 fgArgb = 0xFF000000 | (fg.r << 16) | (fg.g << 8) | fg.b;
    const Uint32 bgArgb = 0xFF000000 | (bg.r << 16) | (bg.g << 8) | bg.b;
#ifdef GDP_COLOR
    if (page != GDP_GUI_PAGE)
    {
        const bool col256 = g_gdpColor.mode != 0;
        const unsigned int lines = col256 ? GDP_VRAM_LINES : GDP_Y_RES;
        const unsigned int pixShift = col256 ? 0 : 4;
        Uint32 palette[GDP_CLUT_SIZE];
        for (int i = 0; i < (col256 ? GDP_CLUT_SIZE : 16); i++)
            palette[i] = 0xFF000000 | gdp_color_rgb((uint8_t)i);
        for (unsigned int r = 0; r < lines; r++)
        {
            const unsigned int y = (lines - 1 - r + shift) & (lines - 1);
            const BYTE *src = &g_gdp.vram[page][y * GDP_X_RES];
            Uint32 *dst = &argb[r * GDP_X_RES];
            for (unsigned int x = 0; x < GDP_X_RES; x++)
                dst[x] = palette[src[x] >> pixShift];
        }
        return (int)lines;
    }
#endif

    for (unsigned int r = 0; r < GDP_Y_RES; r++)
    {
        const unsigned int y = (GDP_Y_RES - 1 - r + shift) & (GDP_Y_RES - 1);
        const BYTE *src = &g_gdp.vram[page][y * GDP_X_RES];
        Uint32 *dst = &argb[r * GDP_X_RES];
        for (unsigned int x = 0; x < GDP_X_RES; x++)
            dst[x] = src[x] ? fgArgb : bgArgb;
    }
    return GDP_Y_RES;
}

/*
 CPU access to the video RAM (68000 SoC window): offset = page * 0x40000 + y * 512 + x,
 i.e. the 4 pages of 256 KB in a row like the kernel addresses of the FPGA.
 */
BYTE gdp64_vram_read(unsigned int offset)
{
    return g_gdp.vram[(offset >> 18) & 3][offset & (GDP_VRAM_SIZE - 1)];
}

void gdp64_vram_write(unsigned int offset, BYTE value)
{
    const int page = (offset >> 18) & 3;
    g_gdp.vram[page][offset & (GDP_VRAM_SIZE - 1)] = value;
    if (page == g_gdp.actualReadPage)
        g_gdp.contentChanged = 1;
}

void gdp64_set_vsync(BYTE vs)
{
    if (vs != 0)
    {
        if( g_gdp.isGuiScreen )
            gdp64_gui_blink_cursor();
        g_gdp.regs.status = (g_gdp.regs.status | 2);
#ifdef GDP_COLOR
        /* CLUT or color mode changed */
        if (g_gdpColor.changed)
        {
            g_gdpColor.changed = false;
            g_gdp.contentChanged = 1;
        }
#endif
        /* now show actual read page if something has changed */
        if (g_gdp.contentChanged == 1)
        {
            static Uint32 frame[GDP_X_RES * GDP_VRAM_LINES];
            /* the emulator GUI page is never scrolled */
            const BYTE scroll = (g_gdp.actualReadPage == GDP_GUI_PAGE) ? 0 : g_gdp.regs.scroll;
            const int lines = gdp64_render(g_gdp.actualReadPage, scroll, frame);
            /* 256 color mode: 512 lines in the same window height like the FPGA video output */
            const SDL_Rect src = {.x = 0, .y = 0, .w = GDP_X_RES, .h = lines};
            SDL_UpdateTexture(g_gdp.texture, &src, frame, GDP_X_RES * sizeof(Uint32));
            const SDL_Rect dest = {.x = 0, .y = 0, .w = GDP_X_RES * g_gdp.xmag, .h = GDP_Y_RES * g_gdp.ymag};
            SDL_RenderClear(g_gdp.renderer);
            SDL_RenderCopy(g_gdp.renderer, g_gdp.texture, &src, &dest);
            SDL_RenderPresent(g_gdp.renderer);
            g_gdp.contentChanged = 0;
        }
    }
    else
    {
        g_gdp.regs.status = (g_gdp.regs.status & 0xFD);
    }
    return;
}

void gdp64_event(SDL_Event *event)
{
   	if (event->type == SDL_MOUSEMOTION ) {
        Uint32 flags = SDL_GetWindowFlags(g_gdp.window);
        if (( flags & SDL_WINDOW_MOUSE_FOCUS ) == 0)
            SDL_RaiseWindow(g_gdp.window);
        //printf("%d.%d\n",event->motion.x/g_gdp.xmag, event->motion.y/g_gdp.ymag);
    }

    /* window uncovered / shown again: the window manager doesn't keep the content, redraw it
       with the next VSync (otherwise only VRAM changes trigger a redraw) */
    if (event->type == SDL_WINDOWEVENT)
    {
        switch (event->window.event)
        {
        case SDL_WINDOWEVENT_EXPOSED:
        case SDL_WINDOWEVENT_SHOWN:
        case SDL_WINDOWEVENT_RESTORED:
        case SDL_WINDOWEVENT_MAXIMIZED:
        case SDL_WINDOWEVENT_SIZE_CHANGED:
        case SDL_WINDOWEVENT_FOCUS_GAINED:
            g_gdp.contentChanged = 1;
            break;
        default:
            break;
        }
    }

    if (event->type == SDL_KEYDOWN)
    {
        /* first evaluate simulation keys */

        if ((event->key.keysym.mod & KMOD_ALT) && event->key.keysym.sym == SDLK_F1)
        {
            Uint32 FullscreenFlag = SDL_WINDOW_FULLSCREEN;
            bool IsFullscreen = SDL_GetWindowFlags(g_gdp.window) & FullscreenFlag;
            SDL_SetWindowFullscreen(g_gdp.window, IsFullscreen ? 0 : FullscreenFlag);
            SDL_ShowCursor(IsFullscreen);
        }
    }
}

int get_x_mag()
{
    return g_gdp.xmag;
}

int get_y_mag()
{
    return g_gdp.ymag;
}