/*
 * Color extension of the GDP936X (avg67/nkc, Tang Nano FPGA): register model.
 *
 *   0xA0  FG color (4bpp: low nibble)      0xA4  CLUT address (auto increment)
 *   0xA1  BG color (4bpp: low nibble)      0xA5  CLUT data high (red)
 *   GDP reg 15 (0x7F) bit 0: 256 colors    0xA7  CLUT data med  (green)
 *                     bit 1: smooth symbols (rounded corners of scaled characters), readable
 *                                          0xA6  CLUT data low  (blue), write stores the entry
 */
#ifndef HEADER__GDP_COLOR
#define HEADER__GDP_COLOR

#include <stdbool.h>
#include <stdint.h>

#define GDP_CLUT_SIZE 256

typedef struct {
    uint8_t fg;                     /* color_reg(7:0)  */
    uint8_t bg;                     /* color_reg(15:8) */
    uint8_t mode;                   /* 0 = 16 colors (4bpp), 1 = 256 colors (8bpp) */
    bool smooth;                    /* reg 15 bit 1: rounded corners of scaled symbols */
    uint8_t clutAddr;
    uint8_t tempHigh;
    uint8_t tempMed;
    bool medWritten;                /* false: 9 bit compatibility format on CLUT write */
    uint32_t clut[GDP_CLUT_SIZE];   /* 0x00RRGGBB */
    bool changed;                   /* CLUT or mode changed -> display must be redrawn */
} gdp_color;

#ifdef __cplusplus
extern "C"
{
#endif

    extern gdp_color g_gdpColor;

    void gdp_color_init(void);      /* power up: default CLUT + reset */
    void gdp_color_reset(void);     /* reset: CLUT is kept like in the FPGA */
    uint8_t gdp_color_in(uint8_t reg);
    void gdp_color_out(uint8_t reg, uint8_t data);   /* reg = 0xA0..0xA7 */
    void gdp_color_set_mode(uint8_t data);           /* GDP register 15 */
    uint8_t gdp_color_get_mode(void);                /* GDP register 15 read: bit 1 smooth, bit 0 256 colors */
    uint8_t gdp_color_fg(void);     /* pen colors as used for drawing (4bpp: 0..15) */
    uint8_t gdp_color_bg(void);
    uint32_t gdp_color_rgb(uint8_t index);

#ifdef __cplusplus
}
#endif

#endif /* HEADER__GDP_COLOR */
