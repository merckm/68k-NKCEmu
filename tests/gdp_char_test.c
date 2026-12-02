/*
 * Unit test for the GDP symbol rasterizer against the behaviour of the FPGA
 * (gdp_character.vhd / gdp_decoder.vhd): pen advance (also with pen up and
 * rotated), tilted symbols with y scaling, the 4x4 block and (color build)
 * the character background of CTRL2 bit 5.
 */
#include <stdio.h>
#include <stdlib.h>
#include "gdp64.h"
#include "config.h"
#ifdef GDP_COLOR
#include "gdp_color.h"
#endif

config g_config;
extern gdp64 g_gdp;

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

static BYTE pix(int x, int y)
{
    return g_gdp.vram[0][y * GDP_X_RES + x];
}

static int count_lit(void)
{
    int n = 0;
    for (int i = 0; i < GDP_X_RES * GDP_Y_RES; i++)
        n += g_gdp.vram[0][i] != 0;
    return n;
}

static void setup(BYTE ctrl1, BYTE ctrl2, BYTE csize, int x, int y)
{
    gdp64_reset();
    gdp64_p70_out(0x04);            /* clear screen */
    gdp64_p71_out(ctrl1);
    gdp64_p72_out(ctrl2);
    gdp64_p73_out(csize);
    gdp64_p78_out((BYTE)(x >> 8));
    gdp64_p79_out((BYTE)x);
    gdp64_p7A_out((BYTE)(y >> 8));
    gdp64_p7B_out((BYTE)y);
}

static void test_advance(void)
{
    /* pen up: no pixels, but the position advances */
    setup(0x02, 0x00, 0x23, 10, 20);
    gdp64_p70_out('A');
    CHECK(count_lit() == 0);
    CHECK(g_gdp.regs.penX == 10 + 6 * 2);
    CHECK(g_gdp.regs.penY == 20);

    /* rotated: advance in y by 6 * ySize */
    setup(0x03, 0x08, 0x23, 100, 20);
    gdp64_p70_out('A');
    CHECK(g_gdp.regs.penX == 100);
    CHECK(g_gdp.regs.penY == 20 + 6 * 3);

    /* 4x4 block: advance by 4 * xSize, rotated 4 * ySize */
    setup(0x03, 0x00, 0x23, 10, 20);
    gdp64_p70_out(0x0B);
    CHECK(g_gdp.regs.penX == 10 + 4 * 2);
    setup(0x03, 0x08, 0x23, 100, 20);
    gdp64_p70_out(0x0B);
    CHECK(g_gdp.regs.penY == 20 + 4 * 3);
}

static void test_block4x4(void)
{
    /* 4x4 pixels at the bottom left of the 5x8 cell */
    setup(0x03, 0x00, 0x11, 40, 10);
    gdp64_p70_out(0x0B);
    CHECK(count_lit() == 16);
    CHECK(pix(40, 10) && pix(43, 13));
    CHECK(!pix(44, 10) && !pix(40, 14));

    /* tilted: x = x0 + column + row */
    setup(0x03, 0x04, 0x11, 40, 10);
    gdp64_p70_out(0x0B);
    CHECK(count_lit() == 16);
    for (int j = 0; j < 4; j++)
        for (int k = 0; k < 4; k++)
            CHECK(pix(40 + j + k, 10 + k));
}

static void test_tilted_y_scaled(void)
{
    /* 5x8 block (all pixels set), xSize 1, ySize 2, tilted: shift per scaled row */
    setup(0x03, 0x04, 0x12, 100, 100);
    gdp64_p70_out(0x0A);
    CHECK(count_lit() == 5 * 16);
    for (int k = 0; k < 16; k++)
    {
        CHECK(pix(100 + k, 100 + k));
        CHECK(pix(104 + k, 100 + k));
    }
    CHECK(!pix(100, 101));
}

static void test_rotated(void)
{
    /* rotated 5x8 block: x = x0 - row, y = y0 + column */
    setup(0x03, 0x08, 0x11, 100, 50);
    gdp64_p70_out(0x0A);
    CHECK(count_lit() == 40);
    CHECK(pix(100, 50) && pix(93, 50) && pix(100, 54) && pix(93, 54));
    CHECK(!pix(101, 50) && !pix(92, 50) && !pix(100, 55));
}

#ifdef GDP_COLOR
static void test_character_background(void)
{
    /* CTRL2 bit 5 + write pen: the cell of the advance width (4x4 block: 4 columns) is
       written, background with BG color */
    setup(0x03, 0x20, 0x11, 40, 10);
    gdp_color_out(0xA0, 0x04);
    gdp_color_out(0xA1, 0x05);
    gdp64_p70_out(0x0B);            /* 4x4 block */
    int fg = 0, bg = 0;
    for (int x = 40; x < 44; x++)
        for (int y = 10; y < 18; y++)
        {
            fg += pix(x, y) == 0x40;
            bg += pix(x, y) == 0x50;
        }
    CHECK(fg == 16);
    CHECK(bg == 32 - 16);
    CHECK(!pix(44, 10) && !pix(40, 18));

    /* characters: 6 columns incl. the gap to the next character, also scaled */
    setup(0x03, 0x20, 0x22, 40, 10);
    gdp_color_out(0xA0, 0x04);
    gdp_color_out(0xA1, 0x05);
    gdp64_p70_out('A');
    int cell = 0;
    for (int x = 40; x < 52; x++)
        for (int y = 10; y < 26; y++)
            cell += pix(x, y) != 0;
    CHECK(cell == 12 * 16);
    CHECK(pix(50, 10) == 0x50 && pix(51, 25) == 0x50);  /* gap column with background */
    CHECK(!pix(52, 10));
    CHECK(g_gdp.regs.penX == 52);

    /* erase pen: no background, symbol pixels with BG color */
    setup(0x01, 0x20, 0x11, 40, 10);
    gdp_color_out(0xA1, 0x05);
    gdp64_p70_out(0x0B);
    CHECK(count_lit() == 16);
    CHECK(pix(40, 10) == 0x50);
}
#endif

#ifdef GDP_COLOR
#define CHECK_EQ(actual, expected) CHECK((long)(actual) == (long)(expected))

/* lit pixels of column x in the rows y0..y0+7 as bit mask (bit 7 = bottom row like the font) */
static int column_bits(int x, int y0)
{
    int bits = 0;
    for (int k = 0; k < 8; k++)
        if (pix(x, y0 + k))
            bits |= 0x80 >> k;
    return bits;
}

static void test_user_font(void)
{
    static const BYTE pattern[5] = {0xFF, 0x00, 0x81, 0x18, 0xAA};

    /* define 'A' (index (0x41 - 0x20) * 5 = 165) in the user font via register 14 */
    setup(0x03, 0x00, 0x11, 0, 0);
    gdp64_p78_out(0x00);
    gdp64_p79_out(165);
    for (int i = 0; i < 5; i++)
        gdp64_p7E_out(pattern[i]);
    CHECK_EQ(g_gdp.regs.penX, 170);                  /* X is incremented after each write */

    /* CTRL2 bit 4 = 0: standard font (unchanged) */
    setup(0x03, 0x00, 0x11, 100, 50);
    gdp64_p70_out('A');
    CHECK_EQ(column_bits(100, 50), 0x7E);            /* 'A' = 7E 09 09 09 7E */
    CHECK_EQ(column_bits(102, 50), 0x09);

    /* CTRL2 bit 4 = 1: user font */
    setup(0x03, 0x10, 0x11, 100, 50);
    gdp64_p70_out('A');
    for (int i = 0; i < 5; i++)
        CHECK_EQ(column_bits(100 + i, 50), pattern[i]);
    CHECK_EQ(g_gdp.regs.penX, 106);

    /* preset user font: '[' is 'Ae' (79 14 14 14 79), 4x4 block also from the user page */
    setup(0x03, 0x10, 0x11, 100, 50);
    gdp64_p70_out('[');
    CHECK_EQ(column_bits(100, 50), 0x79);
    CHECK_EQ(column_bits(102, 50), 0x14);
    setup(0x03, 0x10, 0x11, 200, 50);
    gdp64_p70_out(0x0B);
    CHECK_EQ(column_bits(200, 50), 0xF0);
    CHECK_EQ(column_bits(204, 50), 0x00);

    /* X wraps in bits 8..0, the upper bits are kept */
    setup(0x03, 0x00, 0x11, 0x5FF, 0);
    gdp64_p7E_out(0x00);
    CHECK_EQ(g_gdp.regs.penX, 0x400);
}

/*
 GDP reg 15 bit 1: smoothed symbols like gdp_character.vhd. The expected bitmaps are the
 output of the VHDL simulation (column masks, bit n = row y0 + n).
 */
static unsigned long column_mask(int x, int y0, int rows)
{
    unsigned long bits = 0;
    for (int k = 0; k < rows; k++)
        if (pix(x, y0 + k))
            bits |= 1ul << k;
    return bits;
}

static void check_symbol(BYTE sym, BYTE csize, const unsigned long *cols, int ncols, int rows)
{
    setup(0x03, 0x00, csize, 100, 50);
    gdp_color_set_mode(0x02);
    gdp64_p70_out(sym);
    for (int i = 0; i < ncols; i++)
        CHECK_EQ(column_mask(100 + i, 50, rows), cols[i]);
}

static void test_smooth(void)
{
    static const unsigned long slash22[10] = {0x000030, 0x000070, 0x0000E0, 0x0001C0, 0x000380,
                                              0x000700, 0x000E00, 0x001C00, 0x003800, 0x003000};
    static const unsigned long x33[15] = {0xFC01F8, 0xFE03F8, 0xFF07F8, 0x0F8F80, 0x07DF00,
                                          0x03FE00, 0x01FC00, 0x00F800, 0x01FC00, 0x03FE00,
                                          0x07DF00, 0x0F8F80, 0xFF07F8, 0xFE03F8, 0xFC01F8};
    static const unsigned long o23[10] = {0x3FFFE0, 0x7FFFF0, 0xF800F8, 0xF00078, 0xE00038,
                                          0xE00038, 0xF00078, 0xF800F8, 0x7FFFF0, 0x3FFFE0};
    check_symbol('/', 0x22, slash22, 10, 16);
    check_symbol('X', 0x33, x33, 15, 24);
    check_symbol('O', 0x23, o23, 10, 24);
    CHECK_EQ(g_gdpColor.mode, 0);                    /* bit 0 (256 colors) unchanged */

    /* scale 1: no change */
    setup(0x03, 0x00, 0x11, 100, 50);
    gdp_color_set_mode(0x02);
    gdp64_p70_out('X');
    const int lit = count_lit();
    gdp_color_set_mode(0x00);
    setup(0x03, 0x00, 0x11, 100, 50);
    gdp64_p70_out('X');
    CHECK_EQ(count_lit(), lit);

    /* bit 1 = 0: blocks like before ('/': 5 glyph pixels -> 20 pixels at 2x2, smoothed 28) */
    setup(0x03, 0x00, 0x22, 100, 50);
    gdp_color_set_mode(0x00);
    gdp64_p70_out('/');
    CHECK_EQ(count_lit(), 20);
    /* Ae / Oe of the user font: the dots stay separated (empty row 6 also when smoothed) */
    for (BYTE c = '['; c <= '\\'; c++)
    {
        setup(0x03, 0x10, 0x33, 100, 50);
        gdp_color_set_mode(0x02);
        gdp64_p70_out(c);
        int lit = 0;
        for (int x = 100; x < 115; x++)
            for (int y = 50 + 6 * 3; y < 50 + 7 * 3; y++)
                lit += pix(x, y) != 0;
        CHECK_EQ(lit, 0);
    }
    /* 2x1 (GP menu): no smoothing, the centre of M stays open */
    setup(0x03, 0x00, 0x21, 100, 50);
    gdp_color_set_mode(0x02);
    gdp64_p70_out('M');
    const int m21 = count_lit();
    gdp_color_set_mode(0x00);
    setup(0x03, 0x00, 0x21, 100, 50);
    gdp64_p70_out('M');
    CHECK_EQ(count_lit(), m21);

    /* the raster symbol 0x7F (checkerboard) is never smoothed */
    setup(0x03, 0x00, 0x33, 100, 50);
    gdp_color_set_mode(0x02);
    gdp64_p70_out(0x7F);
    const int smoothed = count_lit();
    gdp_color_set_mode(0x00);
    setup(0x03, 0x00, 0x33, 100, 50);
    gdp64_p70_out(0x7F);
    CHECK_EQ(count_lit(), smoothed);

    gdp_color_reset();
    CHECK_EQ(g_gdpColor.smooth, false);
}
#endif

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

    test_advance();
    test_block4x4();
    test_tilted_y_scaled();
    test_rotated();
#ifdef GDP_COLOR
    test_character_background();
    test_user_font();
    test_smooth();
#endif

    SDL_Quit();
    printf("gdp_char_test: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
