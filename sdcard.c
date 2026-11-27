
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
 SPI interface of the Tang Nano SoC (SPI_Interface.vhd), IO ports 0x00 / 0x01:
   0x00 write CTRL: bit 7 enable, bits 6:4 chip select ("010" card 0, "100" card 1),
                    bit 3 clock polarity, bits 2:0 clock divider
   0x00 read  STATUS: bit 0 ready, bit 1 write collision
   0x01 write: send a byte (starts the transfer), read: received byte
 The transfer is done at once, so the interface is always ready.

 SD card in SPI mode (SDHC, block addressing): CMD0/1/8/9/10/12/13/16/17/18/24/25/55/58/59,
 ACMD41. The CRC is not checked. The card contents is a raw image file (multiple of 512 bytes).
 */
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
#include <string.h>
#include <sys/types.h>
#include "sdcard.h"
#include "log.h"

#ifdef _WIN32
#define sd_fseek _fseeki64
#else
#define sd_fseek fseeko
#endif

enum
{
    SD_STATE_CMD,           /* waiting for a command */
    SD_STATE_READ_MULTI,    /* CMD18: send blocks until CMD12 */
    SD_STATE_WRITE_TOKEN,   /* CMD24: waiting for the start token 0xFE */
    SD_STATE_WRITE_DATA,    /* CMD24 / CMD25: receiving the block */
    SD_STATE_WRITE_MULTI    /* CMD25: waiting for 0xFC (block) or 0xFD (stop) */
};

#define R1_IDLE     0x01
#define R1_ILLEGAL  0x04
#define R1_ADDRESS  0x20
#define R1_PARAM    0x40

#define DATA_ACCEPTED  0x05
#define DATA_WRITE_ERR 0x0D

spi g_spi;

static uint8_t crc7(const uint8_t *data, int len)
{
    uint8_t crc = 0;
    for (int i = 0; i < len; i++)
        for (int bit = 7; bit >= 0; bit--)
        {
            const int fb = ((crc >> 6) ^ (data[i] >> bit)) & 1;
            crc = (uint8_t)((crc << 1) & 0x7F);
            if (fb)
                crc ^= 0x09;
        }
    return (uint8_t)((crc << 1) | 1);
}

static uint16_t crc16(const uint8_t *data, int len)
{
    uint16_t crc = 0;
    for (int i = 0; i < len; i++)
    {
        crc ^= (uint16_t)(data[i] << 8);
        for (int bit = 0; bit < 8; bit++)
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

static void out_byte(sdcard *card, uint8_t b)
{
    if (card->outLen < (int)sizeof(card->out))
        card->out[card->outLen++] = b;
}

static void out_clear(sdcard *card)
{
    card->outLen = 0;
    card->outPos = 0;
}

/* Data block: start token, data, CRC16 */
static void out_data(sdcard *card, const uint8_t *data, int len)
{
    out_byte(card, 0xFF);
    out_byte(card, 0xFE);
    for (int i = 0; i < len; i++)
        out_byte(card, data[i]);
    const uint16_t crc = crc16(data, len);
    out_byte(card, (uint8_t)(crc >> 8));
    out_byte(card, (uint8_t)crc);
}

static bool read_block(sdcard *card, uint32_t block, uint8_t *data)
{
    memset(data, 0xFF, SD_BLOCK);
    if (sd_fseek(card->file, (off_t)block * SD_BLOCK, SEEK_SET) != 0)
        return false;
    return fread(data, 1, SD_BLOCK, card->file) == SD_BLOCK;
}

static bool write_block(sdcard *card, uint32_t block, const uint8_t *data)
{
    if (card->readOnly || sd_fseek(card->file, (off_t)block * SD_BLOCK, SEEK_SET) != 0)
        return false;
    const bool ok = fwrite(data, 1, SD_BLOCK, card->file) == SD_BLOCK;
    fflush(card->file);
    return ok;
}

/* Queue the next block of a multi block read (CMD18) */
static void read_next(sdcard *card)
{
    uint8_t data[SD_BLOCK];
    if (card->block >= card->blocks)
    {
        out_byte(card, 0x08);       /* data error token: out of range */
        card->state = SD_STATE_CMD;
        return;
    }
    if (!read_block(card, card->block, data))
    {
        out_byte(card, 0x01);       /* data error token: error */
        card->state = SD_STATE_CMD;
        return;
    }
    card->block++;
    out_data(card, data, SD_BLOCK);
}

/* CSD version 2.0 (SDHC): C_SIZE = blocks / 1024 - 1 */
static void make_csd(const sdcard *card, uint8_t *csd)
{
    const uint32_t cSize = card->blocks >= 1024 ? card->blocks / 1024 - 1 : 0;
    const uint8_t v[16] = {0x40, 0x0E, 0x00, 0x32, 0x5B, 0x59, 0x00,
                           (uint8_t)((cSize >> 16) & 0x3F), (uint8_t)(cSize >> 8), (uint8_t)cSize,
                           0x7F, 0x80, 0x0A, (uint8_t)(card->readOnly ? 0x50 : 0x40), 0x00, 0x00};
    memcpy(csd, v, 16);
    csd[15] = crc7(csd, 15);
}

static void make_cid(uint8_t *cid)
{
    const uint8_t v[16] = {0x4E, 'N', 'K', 'N', 'K', 'C', 'S', 'D', 0x10,
                           0x12, 0x34, 0x56, 0x78, 0x01, 0xAB, 0x00};
    memcpy(cid, v, 16);
    cid[15] = crc7(cid, 15);
}

static void execute(sdcard *card)
{
    const int cmd = card->cmd[0] & 0x3F;
    const uint32_t arg = ((uint32_t)card->cmd[1] << 24) | ((uint32_t)card->cmd[2] << 16) |
                         ((uint32_t)card->cmd[3] << 8) | card->cmd[4];
    const bool app = card->appCmd;
    uint8_t buf[SD_BLOCK];

    card->appCmd = false;
    card->state = SD_STATE_CMD;
    out_clear(card);
    out_byte(card, 0xFF);           /* NCR: one byte until the response */

    const uint8_t r1 = card->idle ? R1_IDLE : 0x00;
    if (card->idle && !(cmd == 0 || cmd == 1 || cmd == 8 || cmd == 55 || cmd == 58 || cmd == 59 ||
                        (app && cmd == 41)))
    {
        out_byte(card, R1_IDLE | R1_ILLEGAL);
        return;
    }
    if (app && cmd == 41)
    {
        card->idle = false;
        out_byte(card, 0x00);
        return;
    }
    switch (cmd)
    {
    case 0:                         /* GO_IDLE_STATE */
        card->idle = true;
        out_byte(card, R1_IDLE);
        break;
    case 1:                         /* SEND_OP_COND (MMC init, used by the GP) */
        card->idle = false;
        out_byte(card, 0x00);
        break;
    case 8:                         /* SEND_IF_COND: echo voltage and check pattern */
        out_byte(card, r1);
        out_byte(card, 0x00);
        out_byte(card, 0x00);
        out_byte(card, (uint8_t)(arg >> 8) & 0x0F);
        out_byte(card, (uint8_t)arg);
        break;
    case 9:                         /* SEND_CSD */
        make_csd(card, buf);
        out_byte(card, r1);
        out_data(card, buf, 16);
        break;
    case 10:                        /* SEND_CID */
        make_cid(buf);
        out_byte(card, r1);
        out_data(card, buf, 16);
        break;
    case 12:                        /* STOP_TRANSMISSION: stuff byte, R1, busy */
        out_byte(card, 0xFF);
        out_byte(card, r1);
        out_byte(card, 0x00);
        break;
    case 13:                        /* SEND_STATUS: R2 */
        out_byte(card, r1);
        out_byte(card, 0x00);
        break;
    case 16:                        /* SET_BLOCKLEN: fixed 512 for SDHC */
        out_byte(card, arg == SD_BLOCK ? r1 : (uint8_t)(r1 | R1_PARAM));
        break;
    case 17:                        /* READ_SINGLE_BLOCK */
    case 18:                        /* READ_MULTIPLE_BLOCK */
        if (arg >= card->blocks)
        {
            out_byte(card, R1_ADDRESS);
            break;
        }
        out_byte(card, r1);
        card->block = arg;
        read_next(card);
        if (cmd == 18 && card->state == SD_STATE_CMD)
            card->state = SD_STATE_READ_MULTI;
        break;
    case 24:                        /* WRITE_BLOCK */
    case 25:                        /* WRITE_MULTIPLE_BLOCK */
        if (arg >= card->blocks)
        {
            out_byte(card, R1_ADDRESS);
            break;
        }
        out_byte(card, r1);
        card->block = arg;
        card->multiWrite = (cmd == 25);
        card->state = (cmd == 24) ? SD_STATE_WRITE_TOKEN : SD_STATE_WRITE_MULTI;
        break;
    case 55:                        /* APP_CMD */
        card->appCmd = true;
        out_byte(card, r1);
        break;
    case 58:                        /* READ_OCR: power up done, CCS (SDHC), 3.2-3.4 V */
        out_byte(card, r1);
        out_byte(card, card->idle ? 0x40 : 0xC0);
        out_byte(card, 0xFF);
        out_byte(card, 0x80);
        out_byte(card, 0x00);
        break;
    case 59:                        /* CRC_ON_OFF */
        out_byte(card, r1);
        break;
    default:
        out_byte(card, r1 | R1_ILLEGAL);
        break;
    }
}

/* Received a complete write block */
static void write_done(sdcard *card)
{
    const bool ok = card->block < card->blocks && write_block(card, card->block, card->data);
    if (ok)
        card->block++;
    out_clear(card);
    out_byte(card, ok ? DATA_ACCEPTED : DATA_WRITE_ERR);
    out_byte(card, 0x00);           /* busy */
    card->state = (card->multiWrite && ok) ? SD_STATE_WRITE_MULTI : SD_STATE_CMD;
}

bool sd_open(sdcard *card, const char *path)
{
    sd_close(card);
    if (path == NULL || path[0] == '\0')
        return false;
    card->file = fopen(path, "r+b");
    card->readOnly = false;
    if (card->file == NULL)
    {
        card->file = fopen(path, "rb");
        card->readOnly = true;
    }
    if (card->file == NULL)
    {
        log_error("SD card: unable to open %s", path);
        return false;
    }
    sd_fseek(card->file, 0, SEEK_END);
#ifdef _WIN32
    const long long size = _ftelli64(card->file);
#else
    const long long size = (long long)ftello(card->file);
#endif
    card->blocks = (uint32_t)(size / SD_BLOCK);
    card->idle = true;
    if (size % (1024 * SD_BLOCK) != 0)
        log_warn("SD card %s: size is no multiple of 512 KB, the card shows %u KB",
                 path, (unsigned int)(card->blocks / 1024 * 512));
    log_info("SD card %s: %u blocks (%u MB)%s", path, (unsigned int)card->blocks,
             (unsigned int)(card->blocks / 2048), card->readOnly ? ", read only" : "");
    return true;
}

void sd_close(sdcard *card)
{
    if (card->file != NULL)
        fclose(card->file);
    memset(card, 0, sizeof(*card));
}

void sd_select(sdcard *card, bool selected)
{
    if (selected == card->selected)
        return;
    card->selected = selected;
    if (!selected)
    {
        /* an incomplete command or write is aborted */
        card->cmdLen = 0;
        out_clear(card);
        card->state = SD_STATE_CMD;
    }
}

uint8_t sd_xfer(sdcard *card, uint8_t in)
{
    if (card->file == NULL || !card->selected)
        return 0xFF;

    uint8_t out = 0xFF;
    if (card->outPos < card->outLen)
        out = card->out[card->outPos++];
    else
    {
        out_clear(card);
        if (card->state == SD_STATE_READ_MULTI)
            read_next(card);
    }

    switch (card->state)
    {
    case SD_STATE_WRITE_DATA:
        card->data[card->dataLen++] = in;
        if (card->dataLen == SD_BLOCK + 2)
            write_done(card);
        return out;
    case SD_STATE_WRITE_TOKEN:
    case SD_STATE_WRITE_MULTI:
        if ((card->state == SD_STATE_WRITE_TOKEN && in == 0xFE) ||
            (card->state == SD_STATE_WRITE_MULTI && in == 0xFC))
        {
            card->dataLen = 0;
            card->state = SD_STATE_WRITE_DATA;
            return out;
        }
        if (card->state == SD_STATE_WRITE_MULTI && in == 0xFD)
        {
            out_clear(card);
            out_byte(card, 0xFF);
            out_byte(card, 0x00);   /* busy */
            card->state = SD_STATE_CMD;
            return out;
        }
        break;
    default:
        break;
    }

    if (card->cmdLen > 0 || (in & 0xC0) == 0x40)
    {
        card->cmd[card->cmdLen++] = in;
        if (card->cmdLen == 6)
        {
            card->cmdLen = 0;
            execute(card);
        }
    }
    return out;
}

static void spi_select(void)
{
    const unsigned int cs = (g_spi.ctrl >> 4) & 7;
    sd_select(&g_spi.card[0], cs == 2);
    sd_select(&g_spi.card[1], cs == 4);
}

void spi_init(const char *card0, const char *card1)
{
    spi_close();
    sd_open(&g_spi.card[0], card0);
    sd_open(&g_spi.card[1], card1);
}

void spi_reset(void)
{
    g_spi.ctrl = 0;
    g_spi.rx = 0;
    spi_select();
}

void spi_close(void)
{
    for (int i = 0; i < SD_CARDS; i++)
        sd_close(&g_spi.card[i]);
    g_spi.ctrl = 0;
    g_spi.rx = 0;
}

unsigned int spi_in(unsigned int reg)
{
    if (reg == 0)
        return 0x01;                /* ready, no write collision */
    return g_spi.rx;
}

void spi_out(unsigned int reg, unsigned int value)
{
    if (reg == 0)
    {
        g_spi.ctrl = (uint8_t)value;
        spi_select();
        return;
    }
    if (!(g_spi.ctrl & 0x80))
        return;                     /* interface disabled: no clock */
    const uint8_t mosi = (uint8_t)value;
    uint8_t miso = 0xFF;            /* pull up without a selected card */
    for (int i = 0; i < SD_CARDS; i++)
        if (g_spi.card[i].selected)
            miso &= sd_xfer(&g_spi.card[i], mosi);
    g_spi.rx = miso;
}
