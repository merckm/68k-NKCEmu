/*
 * Color extension of the GDP936X (avg67/nkc, Tang Nano FPGA): register model.
 * Behaviour follows gdp_top.vhd (registers), gdp_decoder.vhd (register 15)
 * and gdp_clut_256_24.vhd (default CLUT).
 */
#include <string.h>
#include "gdp_color.h"

gdp_color g_gdpColor;

/* Power-up contents of the CLUT (gdp_clut_256_24.vhd, 256 color ANSI palette) */
static const uint32_t defaultClut[GDP_CLUT_SIZE] = {
    0x000000, 0xFFFFFF, 0xFFFF00, 0x00FF00, 0xFF0000, 0x0000FF, 0x8000FF, 0x00FFFF,
    0x404040, 0x808080, 0x606000, 0x006000, 0x600000, 0x000060, 0x600060, 0x006060,
    0x373737, 0x37375F, 0x373787, 0x3737AF, 0x3737D7, 0x3737FF, 0x375F37, 0x375F5F,
    0x375F87, 0x375FAF, 0x375FD7, 0x375FFF, 0x378737, 0x37875F, 0x378787, 0x3787AF,
    0x3787D7, 0x3787FF, 0x37AF37, 0x37AF5F, 0x37AF87, 0x37AFAF, 0x37AFD7, 0x37AFFF,
    0x37D737, 0x37D75F, 0x37D787, 0x37D7AF, 0x37D7D7, 0x37D7FF, 0x37FF37, 0x37FF5F,
    0x37FF87, 0x37FFAF, 0x37FFD7, 0x37FFFF, 0x5F3737, 0x5F375F, 0x5F3787, 0x5F37AF,
    0x5F37D7, 0x5F37FF, 0x5F5F37, 0x5F5F5F, 0x5F5F87, 0x5F5FAF, 0x5F5FD7, 0x5F5FFF,
    0x5F8737, 0x5F875F, 0x5F8787, 0x5F87AF, 0x5F87D7, 0x5F87FF, 0x5FAF37, 0x5FAF5F,
    0x5FAF87, 0x5FAFAF, 0x5FAFD7, 0x5FAFFF, 0x5FD737, 0x5FD75F, 0x5FD787, 0x5FD7AF,
    0x5FD7D7, 0x5FD7FF, 0x5FFF37, 0x5FFF5F, 0x5FFF87, 0x5FFFAF, 0x5FFFD7, 0x5FFFFF,
    0x873737, 0x87375F, 0x873787, 0x8737AF, 0x8737D7, 0x8737FF, 0x875F37, 0x875F5F,
    0x875F87, 0x875FAF, 0x875FD7, 0x875FFF, 0x878737, 0x87875F, 0x878787, 0x8787AF,
    0x8787D7, 0x8787FF, 0x87AF37, 0x87AF5F, 0x87AF87, 0x87AFAF, 0x87AFD7, 0x87AFFF,
    0x87D737, 0x87D75F, 0x87D787, 0x87D7AF, 0x87D7D7, 0x87D7FF, 0x87FF37, 0x87FF5F,
    0x87FF87, 0x87FFAF, 0x87FFD7, 0x87FFFF, 0xAF3737, 0xAF375F, 0xAF3787, 0xAF37AF,
    0xAF37D7, 0xAF37FF, 0xAF5F37, 0xAF5F5F, 0xAF5F87, 0xAF5FAF, 0xAF5FD7, 0xAF5FFF,
    0xAF8737, 0xAF875F, 0xAF8787, 0xAF87AF, 0xAF87D7, 0xAF87FF, 0xAFAF37, 0xAFAF5F,
    0xAFAF87, 0xAFAFAF, 0xAFAFD7, 0xAFAFFF, 0xAFD737, 0xAFD75F, 0xAFD787, 0xAFD7AF,
    0xAFD7D7, 0xAFD7FF, 0xAFFF37, 0xAFFF5F, 0xAFFF87, 0xAFFFAF, 0xAFFFD7, 0xAFFFFF,
    0xD73737, 0xD7375F, 0xD73787, 0xD737AF, 0xD737D7, 0xD737FF, 0xD75F37, 0xD75F5F,
    0xD75F87, 0xD75FAF, 0xD75FD7, 0xD75FFF, 0xD78737, 0xD7875F, 0xD78787, 0xD787AF,
    0xD787D7, 0xD787FF, 0xD7AF37, 0xD7AF5F, 0xD7AF87, 0xD7AFAF, 0xD7AFD7, 0xD7AFFF,
    0xD7D737, 0xD7D75F, 0xD7D787, 0xD7D7AF, 0xD7D7D7, 0xD7D7FF, 0xD7FF37, 0xD7FF5F,
    0xD7FF87, 0xD7FFAF, 0xD7FFD7, 0xD7FFFF, 0xFF3737, 0xFF375F, 0xFF3787, 0xFF37AF,
    0xFF37D7, 0xFF37FF, 0xFF5F37, 0xFF5F5F, 0xFF5F87, 0xFF5FAF, 0xFF5FD7, 0xFF5FFF,
    0xFF8737, 0xFF875F, 0xFF8787, 0xFF87AF, 0xFF87D7, 0xFF87FF, 0xFFAF37, 0xFFAF5F,
    0xFFAF87, 0xFFAFAF, 0xFFAFD7, 0xFFAFFF, 0xFFD737, 0xFFD75F, 0xFFD787, 0xFFD7AF,
    0xFFD7D7, 0xFFD7FF, 0xFFFF37, 0xFFFF5F, 0xFFFF87, 0xFFFFAF, 0xFFFFD7, 0xFFFFFF,
    0x080808, 0x121212, 0x1C1C1C, 0x262626, 0x303030, 0x3A3A3A, 0x444444, 0x4E4E4E,
    0x585858, 0x626262, 0x6C6C6C, 0x767676, 0x808080, 0x8A8A8A, 0x949494, 0x9E9E9E,
    0xA8A8A8, 0xB2B2B2, 0xBCBCBC, 0xC6C6C6, 0xD0D0D0, 0xDADADA, 0xE4E4E4, 0xEEEEEE,
};

void gdp_color_init(void)
{
    memcpy(g_gdpColor.clut, defaultClut, sizeof(g_gdpColor.clut));
    gdp_color_reset();
}

void gdp_color_reset(void)
{
    g_gdpColor.fg = 0x01;           /* bg: black, fg: white */
    g_gdpColor.bg = 0x00;
    g_gdpColor.mode = 0;
    g_gdpColor.smooth = false;
    g_gdpColor.clutAddr = 0;
    g_gdpColor.tempHigh = 0;
    g_gdpColor.tempMed = 0;
    g_gdpColor.medWritten = false;
    g_gdpColor.changed = true;
}

uint8_t gdp_color_in(uint8_t reg)
{
    uint8_t data = 0;
    const uint32_t entry = g_gdpColor.clut[g_gdpColor.clutAddr];

    switch (reg)
    {
    case 0xA0:
        data = g_gdpColor.mode ? g_gdpColor.fg : (g_gdpColor.fg & 0x0F);
        break;
    case 0xA1:
        data = g_gdpColor.mode ? g_gdpColor.bg : (g_gdpColor.bg & 0x0F);
        break;
    case 0xA4:
        data = g_gdpColor.clutAddr;
        break;
    case 0xA5:
        data = (entry >> 16) & 0xFF;
        break;
    case 0xA6:
        data = entry & 0xFF;
        g_gdpColor.clutAddr++;
        break;
    case 0xA7:
        data = (entry >> 8) & 0xFF;
        break;
    default:
        break;
    }
    return data;
}

void gdp_color_out(uint8_t reg, uint8_t data)
{
    switch (reg)
    {
    case 0xA0:
        g_gdpColor.fg = data;
        /* don't allow black on black (4bpp) */
        if (g_gdpColor.mode == 0 && (data & 0x0F) == 0 && (g_gdpColor.bg & 0x0F) == 0)
            g_gdpColor.fg = (data & 0xF0) | 0x01;
        break;
    case 0xA1:
        /* the check uses the old FG value like the FPGA */
        if (g_gdpColor.mode == 0 && (data & 0x0F) == 0 && (g_gdpColor.fg & 0x0F) == 0)
            g_gdpColor.fg = (g_gdpColor.fg & 0xF0) | 0x01;
        g_gdpColor.bg = data;
        break;
    case 0xA4:
        g_gdpColor.clutAddr = data;
        break;
    case 0xA5:
        g_gdpColor.tempHigh = data;
        break;
    case 0xA6:
    {
        uint32_t entry;
        if (g_gdpColor.medWritten)
            entry = ((uint32_t)g_gdpColor.tempHigh << 16) | ((uint32_t)g_gdpColor.tempMed << 8) | data;
        else
            /* compatibility mode: 9 bit RRRGGGBBB, R(2) = bit 0 of the high register */
            entry = ((uint32_t)(((g_gdpColor.tempHigh & 0x01) << 2) | (data >> 6)) << 21) |
                    ((uint32_t)((data >> 3) & 0x07) << 13) |
                    ((uint32_t)(data & 0x07) << 5);
        g_gdpColor.clut[g_gdpColor.clutAddr] = entry;
        g_gdpColor.clutAddr++;
        g_gdpColor.medWritten = false;
        g_gdpColor.changed = true;
        break;
    }
    case 0xA7:
        g_gdpColor.tempMed = data;
        g_gdpColor.medWritten = true;
        break;
    default:
        break;
    }
}

void gdp_color_set_mode(uint8_t data)
{
    const uint8_t mode = data & 0x01;
    if (mode != g_gdpColor.mode)
        g_gdpColor.changed = true;
    g_gdpColor.mode = mode;
    g_gdpColor.smooth = (data & 0x02) != 0;
}

uint8_t gdp_color_get_mode(void)
{
    return (uint8_t)((g_gdpColor.smooth ? 0x02 : 0x00) | (g_gdpColor.mode & 0x01));
}

uint8_t gdp_color_fg(void)
{
    return g_gdpColor.mode ? g_gdpColor.fg : (g_gdpColor.fg & 0x0F);
}

uint8_t gdp_color_bg(void)
{
    return g_gdpColor.mode ? g_gdpColor.bg : (g_gdpColor.bg & 0x0F);
}

uint32_t gdp_color_rgb(uint8_t index)
{
    return g_gdpColor.clut[index];
}
