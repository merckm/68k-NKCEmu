/*
 * Unit test for the GDP page handling: write page / display page (register 0x60),
 * clear screen on the write page, hardscroll (register 0x61) and clipping at the
 * 256 visible lines of the 4bpp mode, 256 color mode (512x512, color build).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

static Uint32 frame[GDP_X_RES * GDP_VRAM_LINES];

static void select_pages(int writePage, int displayPage)
{
    gdp64_p60_out((BYTE)((writePage << 6) | (displayPage << 4)));
}

/* Draw a single pixel at GDP coordinates (y = 0 is the bottom line) */
static void plot(int x, int y)
{
    gdp64_p71_out(0x03);            /* pen down, write pen */
    gdp64_p78_out((BYTE)(x >> 8));
    gdp64_p79_out((BYTE)x);
    gdp64_p7A_out((BYTE)(y >> 8));
    gdp64_p7B_out((BYTE)y);
    gdp64_p70_out(0x80);            /* short vector with length 0 */
}

static bool lit(const BYTE *page, int x, int y)
{
    return page[y * GDP_X_RES + x] != 0;
}

static int count_lit_vram(int page, int firstLine, int lines)
{
    int n = 0;
    for (int i = firstLine * GDP_X_RES; i < (firstLine + lines) * GDP_X_RES; i++)
        n += g_gdp.vram[page][i] != 0;
    return n;
}

/* Number of lit pixels in the rendered frame, position of the last one */
static int count_lit_frame(int *row, int *col)
{
    int n = 0;
    for (int i = 0; i < GDP_X_RES * GDP_Y_RES; i++)
    {
        if ((frame[i] & 0xFFFFFF) != 0)
        {
            n++;
            *row = i / GDP_X_RES;
            *col = i % GDP_X_RES;
        }
    }
    return n;
}

static void test_write_page(void)
{
    for (int wp = 0; wp < 4; wp++)
    {
        gdp64_reset();
        for (int p = 0; p < 4; p++)
        {
            select_pages(p, 0);
            gdp64_p70_out(0x04);    /* clear screen */
        }
        select_pages(wp, 0);
        plot(10, 20);
        for (int p = 0; p < 4; p++)
            CHECK(lit(g_gdp.vram[p], 10, 20) == (p == wp));
        CHECK(count_lit_vram(wp, 0, GDP_VRAM_LINES) == 1);
    }
}

static void test_clear_only_write_page(void)
{
    gdp64_reset();
    select_pages(3, 0);
    gdp64_p71_out(0x02);            /* write pen */
    gdp64_p70_out(0x0C);            /* fill screen with pen color */
    CHECK(count_lit_vram(3, 0, GDP_Y_RES) == GDP_X_RES * GDP_Y_RES);
    select_pages(1, 0);
    plot(1, 1);
    gdp64_p70_out(0x04);            /* clear write page 1 */
    CHECK(count_lit_vram(1, 0, GDP_Y_RES) == 0);
    CHECK(count_lit_vram(3, 0, GDP_Y_RES) == GDP_X_RES * GDP_Y_RES);
}

static void test_display_page_and_scroll(void)
{
    static const int scrolls[] = {0x00, 0x01, 0x02, 0x03, 0x40, 0x81, 0xFE, 0xFF};
    int row, col;

    gdp64_reset();
    for (int p = 0; p < 4; p++)
    {
        select_pages(p, 0);
        gdp64_p70_out(0x04);
    }
    select_pages(2, 0);
    plot(10, 20);

    gdp64_render(0, 0, frame);
    CHECK(count_lit_frame(&row, &col) == 0);

    for (size_t i = 0; i < sizeof(scrolls) / sizeof(scrolls[0]); i++)
    {
        const int s = scrolls[i];
        /* line y is shown in screen row (255 - y + (scroll & 0xFE)) mod 256, bit 0 is ignored */
        const int expRow = (255 - 20 + (s & 0xFE)) & 0xFF;
        gdp64_render(2, (BYTE)s, frame);
        CHECK(count_lit_frame(&row, &col) == 1);
        CHECK(row == expRow);
        CHECK(col == 10);
    }

    /* wrap around: with scroll 2 the two bottom lines are shown at the top */
    plot(0, 0);
    plot(1, 1);
    plot(2, 255);
    gdp64_render(2, 0x02, frame);
    CHECK((frame[1 * GDP_X_RES + 0] & 0xFFFFFF) != 0);       /* y = 0   -> row 1 */
    CHECK((frame[0 * GDP_X_RES + 1] & 0xFFFFFF) != 0);       /* y = 1   -> row 0 */
    CHECK((frame[2 * GDP_X_RES + 2] & 0xFFFFFF) != 0);       /* y = 255 -> row 2 */
}

static void test_clipping_4bpp(void)
{
    gdp64_reset();
    select_pages(0, 0);
    gdp64_p70_out(0x04);
    plot(5, 256);
    plot(5, 300);
    plot(512, 5);
    CHECK(count_lit_vram(0, 0, GDP_VRAM_LINES) == 0);
    plot(511, 255);
    CHECK(lit(g_gdp.vram[0], 511, 255));
    CHECK(count_lit_vram(0, GDP_Y_RES, GDP_VRAM_LINES - GDP_Y_RES) == 0);
}

#ifdef GDP_COLOR
/* 256 color mode (GDP reg 15 bit 0) like gdp_kernel.vhd / gdp_video.vhd: 512x512, one byte
   per pixel as CLUT index, clear screen and clipping on 512 lines, scroll wraps at 512 lines */
static void test_256_colors(void)
{
    gdp64_reset();
    select_pages(1, 1);
    gdp_color_set_mode(0x01);
    gdp_color_out(0xA1, 0x37);      /* background */
    gdp64_p70_out(0x04);            /* clear screen */
    CHECK(g_gdp.vram[1][0] == 0x37);
    CHECK(g_gdp.vram[1][GDP_VRAM_SIZE - 1] == 0x37);
    gdp_color_out(0xA1, 0x00);
    gdp64_p70_out(0x04);
    CHECK(count_lit_vram(1, 0, GDP_VRAM_LINES) == 0);

    gdp_color_out(0xA0, 0xA5);      /* foreground: 8 bit */
    plot(10, 400);
    plot(511, 511);
    plot(5, 512);                   /* outside */
    CHECK(g_gdp.vram[1][400 * GDP_X_RES + 10] == 0xA5);
    CHECK(g_gdp.vram[1][511 * GDP_X_RES + 511] == 0xA5);
    CHECK(count_lit_vram(1, 0, GDP_VRAM_LINES) == 2);

    /* character in the upper half */
    gdp64_p73_out(0x11);
    gdp64_p78_out(0);
    gdp64_p79_out(100);
    gdp64_p7A_out(300 >> 8);
    gdp64_p7B_out(300 & 0xFF);
    gdp64_p70_out('H');
    CHECK(count_lit_vram(1, 300, 8) > 0);
    CHECK(count_lit_vram(1, 0, GDP_VRAM_LINES) == 2 + count_lit_vram(1, 300, 8));

    const Uint32 fgArgb = 0xFF000000 | gdp_color_rgb(0xA5);
    CHECK(gdp64_render(1, 0, frame) == GDP_VRAM_LINES);
    CHECK(frame[(511 - 400) * GDP_X_RES + 10] == fgArgb);
    CHECK(frame[0 * GDP_X_RES + 511] == fgArgb);
    plot(3, 0);
    CHECK(gdp64_render(1, 0x11, frame) == GDP_VRAM_LINES);    /* bit 0 ignored: 16 lines */
    CHECK(frame[(511 - 400 + 16) * GDP_X_RES + 10] == fgArgb);
    CHECK(frame[16 * GDP_X_RES + 511] == fgArgb);              /* line 511 -> row 16 */
    CHECK(frame[15 * GDP_X_RES + 3] == fgArgb);                /* line 0 wraps to row 15 */

    /* back to 16 colors: 256 lines, upper nibble */
    gdp_color_set_mode(0x00);
    CHECK(gdp64_render(1, 0, frame) == GDP_Y_RES);
    plot(20, 300);
    CHECK(g_gdp.vram[1][300 * GDP_X_RES + 20] == 0);
}
#endif

static void test_content_changed(void)
{
    gdp64_reset();
    g_gdp.contentChanged = 0;
    select_pages(0, 1);             /* display page changed */
    CHECK(g_gdp.contentChanged == 1);
    g_gdp.contentChanged = 0;
    select_pages(0, 1);             /* unchanged */
    CHECK(g_gdp.contentChanged == 0);
    gdp64_p61_out(0x10);            /* scroll changed */
    CHECK(g_gdp.contentChanged == 1);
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

    test_write_page();
    test_clear_only_write_page();
    test_display_page_and_scroll();
    test_clipping_4bpp();
    test_content_changed();
#ifdef GDP_COLOR
    test_256_colors();
#endif

    SDL_Quit();
    printf("gdp_page_test: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
