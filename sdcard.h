
/**************************************************************************************
 *   Copyright (C) 2026 by Andreas Voggeneder                                         *
 *   andreas_v@gmx.at                                                                 *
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
 SPI interface of the Tang Nano SoC (SPI_Interface.vhd) with SD cards in SPI mode.
 */
#ifndef HEADER__SDCARD
#define HEADER__SDCARD

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define SPI_CTRL 0x00   /* w: control, r: status (bit 0 ready, bit 1 write collision) */
#define SPI_DATA 0x01   /* w: start a transfer, r: received byte */

#define SD_CARDS     2
#define SD_BLOCK     512

typedef struct
{
    FILE *file;
    bool readOnly;
    uint32_t blocks;            /* card size in 512 byte blocks */
    bool selected;
    bool idle;                  /* idle state until CMD1 / ACMD41 */
    bool appCmd;                /* last command was CMD55 */
    uint8_t cmd[6];
    int cmdLen;
    uint8_t out[SD_BLOCK + 8];  /* bytes the card sends next */
    int outLen;
    int outPos;
    int state;                  /* SD_STATE_xxx in sdcard.c */
    uint32_t block;             /* next block of a multi block read / write */
    bool multiWrite;            /* CMD25 */
    uint8_t data[SD_BLOCK + 2]; /* received write data + CRC */
    int dataLen;
} sdcard;

typedef struct
{
    uint8_t ctrl;
    uint8_t rx;
    sdcard card[SD_CARDS];
} spi;

extern spi g_spi;

#ifdef __cplusplus
extern "C"
{
#endif
    /* SD card model, one byte full duplex: returns MISO while MOSI = in */
    bool sd_open(sdcard *card, const char *path);
    void sd_close(sdcard *card);
    void sd_select(sdcard *card, bool selected);
    uint8_t sd_xfer(sdcard *card, uint8_t in);

    /* SPI interface */
    void spi_init(const char *card0, const char *card1);
    void spi_reset(void);
    void spi_close(void);
    unsigned int spi_in(unsigned int reg);
    void spi_out(unsigned int reg, unsigned int value);
#ifdef __cplusplus
}
#endif

#endif /* HEADER__SDCARD */
