/* Unit tests for the GDP color register model (gdp_color.c) */
#include <stdio.h>
#include "gdp_color.h"

static int failures = 0;

#define CHECK_EQ(actual, expected)                                                       \
    do {                                                                                 \
        unsigned long a_ = (unsigned long)(actual), e_ = (unsigned long)(expected);      \
        if (a_ != e_) {                                                                  \
            printf("%s:%d: %s = 0x%lX, expected 0x%lX\n", __FILE__, __LINE__, #actual,   \
                   a_, e_);                                                              \
            failures++;                                                                  \
        }                                                                                \
    } while (0)

static void test_reset_values(void)
{
    gdp_color_init();
    CHECK_EQ(gdp_color_in(0xA0), 0x01);
    CHECK_EQ(gdp_color_in(0xA1), 0x00);
    CHECK_EQ(gdp_color_in(0xA4), 0x00);
    CHECK_EQ(gdp_color_rgb(0), 0x000000);
    CHECK_EQ(gdp_color_rgb(1), 0xFFFFFF);
    CHECK_EQ(gdp_color_rgb(4), 0xFF0000);
    CHECK_EQ(gdp_color_rgb(15), 0x006060);
    CHECK_EQ(gdp_color_rgb(255), 0xEEEEEE);
}

static void test_fg_bg_4bpp(void)
{
    gdp_color_init();
    gdp_color_out(0xA0, 0x34);
    gdp_color_out(0xA1, 0x58);
    CHECK_EQ(gdp_color_in(0xA0), 0x04);     /* 4bpp: only low nibble readable */
    CHECK_EQ(gdp_color_in(0xA1), 0x08);
    CHECK_EQ(gdp_color_fg(), 0x04);
    CHECK_EQ(gdp_color_bg(), 0x08);

    /* black on black is not allowed: FG becomes 1 */
    gdp_color_out(0xA1, 0x00);
    gdp_color_out(0xA0, 0x00);
    CHECK_EQ(gdp_color_fg(), 0x01);
    gdp_color_out(0xA0, 0x00);              /* FG black, BG black -> FG 1 */
    CHECK_EQ(gdp_color_fg(), 0x01);
    gdp_color_out(0xA1, 0x05);
    gdp_color_out(0xA0, 0x00);              /* FG black allowed on non-black BG */
    CHECK_EQ(gdp_color_fg(), 0x00);
    gdp_color_out(0xA1, 0x00);              /* BG black while FG black -> FG 1 */
    CHECK_EQ(gdp_color_fg(), 0x01);
    CHECK_EQ(gdp_color_bg(), 0x00);
}

static void test_fg_bg_8bpp(void)
{
    gdp_color_init();
    gdp_color_set_mode(0x01);
    gdp_color_out(0xA0, 0xC0);
    gdp_color_out(0xA1, 0x00);
    CHECK_EQ(gdp_color_in(0xA0), 0xC0);     /* no black-on-black rule in 8bpp */
    CHECK_EQ(gdp_color_fg(), 0xC0);
    CHECK_EQ(gdp_color_bg(), 0x00);
}

static void test_clut_24bit_write_read(void)
{
    gdp_color_init();
    g_gdpColor.changed = false;
    gdp_color_out(0xA4, 0x10);
    gdp_color_out(0xA5, 0x12);
    gdp_color_out(0xA7, 0x34);
    gdp_color_out(0xA6, 0x56);              /* stores entry, auto increment */
    CHECK_EQ(gdp_color_rgb(0x10), 0x123456);
    CHECK_EQ(gdp_color_in(0xA4), 0x11);
    CHECK_EQ(g_gdpColor.changed, 1);

    gdp_color_out(0xA5, 0xAB);
    gdp_color_out(0xA7, 0xCD);
    gdp_color_out(0xA6, 0xEF);
    CHECK_EQ(gdp_color_rgb(0x11), 0xABCDEF);

    gdp_color_out(0xA4, 0x10);
    CHECK_EQ(gdp_color_in(0xA5), 0x12);
    CHECK_EQ(gdp_color_in(0xA7), 0x34);
    CHECK_EQ(gdp_color_in(0xA6), 0x56);     /* read low increments */
    CHECK_EQ(gdp_color_in(0xA4), 0x11);
    CHECK_EQ(gdp_color_in(0xA5), 0xAB);

    /* address wraps at 256 */
    gdp_color_out(0xA4, 0xFF);
    gdp_color_out(0xA7, 0x00);
    gdp_color_out(0xA6, 0x00);
    CHECK_EQ(gdp_color_in(0xA4), 0x00);
}

static void test_clut_compat_9bit(void)
{
    gdp_color_init();
    gdp_color_out(0xA4, 0x02);
    gdp_color_out(0xA5, 0x01);              /* R(2) */
    gdp_color_out(0xA6, 0xFF);              /* R(1:0)=11 G=111 B=111 */
    CHECK_EQ(gdp_color_rgb(2), 0xE0E0E0);

    gdp_color_out(0xA5, 0x00);
    gdp_color_out(0xA6, 0x5C);              /* 01 011 100: R=001 G=011 B=100 */
    CHECK_EQ(gdp_color_rgb(3), 0x206080);

    /* a 24 bit write only applies to the next A6 write, then compat mode again */
    gdp_color_out(0xA5, 0x11);
    gdp_color_out(0xA7, 0x22);
    gdp_color_out(0xA6, 0x33);
    CHECK_EQ(gdp_color_rgb(4), 0x112233);
    gdp_color_out(0xA5, 0x00);
    gdp_color_out(0xA6, 0x07);
    CHECK_EQ(gdp_color_rgb(5), 0x0000E0);
}

static void test_reset_keeps_clut(void)
{
    gdp_color_init();
    gdp_color_out(0xA5, 0x11);
    gdp_color_out(0xA7, 0x22);
    gdp_color_out(0xA6, 0x33);
    gdp_color_set_mode(1);
    gdp_color_out(0xA0, 0x77);
    gdp_color_reset();
    CHECK_EQ(gdp_color_rgb(0), 0x112233);
    CHECK_EQ(g_gdpColor.mode, 0);
    CHECK_EQ(gdp_color_fg(), 0x01);
    CHECK_EQ(gdp_color_in(0xA4), 0x00);
}

static void test_mode_change_flag(void)
{
    gdp_color_init();
    g_gdpColor.changed = false;
    gdp_color_set_mode(0x00);
    CHECK_EQ(g_gdpColor.changed, 0);
    gdp_color_set_mode(0xFF);
    CHECK_EQ(g_gdpColor.mode, 1);
    CHECK_EQ(g_gdpColor.changed, 1);
}

int main(void)
{
    test_reset_values();
    test_fg_bg_4bpp();
    test_fg_bg_8bpp();
    test_clut_24bit_write_read();
    test_clut_compat_9bit();
    test_reset_keeps_clut();
    test_mode_change_flag();
    printf("gdp_color_test: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
