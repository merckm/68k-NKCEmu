/*
 * Unit test of the SPI interface and the SD card model (sdcard.c), using the
 * command sequences of the GP SD driver (SDIO.ASM, hardware SPI).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "sdcard.h"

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

#define IMAGE   "sd_test.img"
#define BLOCKS  4096                    /* 2 MB */
#define CTRL_ON 0x82                    /* SDCTL of the GP: enable, divider 2 */
#define CS0     0x20                    /* SPIH0_CS: bit 5 */
#define CS1     0x40                    /* SPIH1_CS: bit 6 */

static unsigned int g_cs = CS0;

static unsigned int xfer(unsigned int b)
{
    spi_out(SPI_DATA, b);
    CHECK_EQ(spi_in(SPI_CTRL) & 1, 1);
    return spi_in(SPI_DATA);
}

static unsigned int rd(void) { return xfer(0xFF); }

static void deselect(void) { spi_out(SPI_CTRL, CTRL_ON); }

/* sd1wrcmd: deselect, 8 clocks, select, 6 command bytes, wait for the response */
static unsigned int command(unsigned int cmd, unsigned long arg)
{
    deselect();
    xfer(0xFF);
    spi_out(SPI_CTRL, CTRL_ON | g_cs);
    xfer(0x40 | cmd);
    xfer((arg >> 24) & 0xFF);
    xfer((arg >> 16) & 0xFF);
    xfer((arg >> 8) & 0xFF);
    xfer(arg & 0xFF);
    xfer(cmd == 0 ? 0x95 : 0xFF);
    unsigned int r = 0xFF;
    for (int i = 0; i <= 100 && r == 0xFF; i++)
        r = rd();
    return r;
}

static unsigned int crc16(const unsigned char *d, int n)
{
    unsigned int crc = 0;
    for (int i = 0; i < n; i++)
    {
        crc ^= (unsigned int)d[i] << 8;
        for (int b = 0; b < 8; b++)
            crc = ((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1) & 0xFFFF;
    }
    return crc;
}

/* wait for the start token, read the block, check the CRC16 */
static bool read_data(unsigned char *buf, int n)
{
    int i;
    for (i = 0; i < 100 && rd() != 0xFE; i++)
        ;
    if (i == 100)
        return false;
    for (i = 0; i < n; i++)
        buf[i] = (unsigned char)rd();
    unsigned int crc = rd() << 8;
    crc |= rd();
    CHECK_EQ(crc, crc16(buf, n));
    return true;
}

static void fill(unsigned char *buf, unsigned int block, unsigned int seed)
{
    for (int i = 0; i < SD_BLOCK; i++)
        buf[i] = (unsigned char)(block * 7 + i + seed);
}

static void make_image(void)
{
    unsigned char buf[SD_BLOCK];
    FILE *f = fopen(IMAGE, "wb");
    for (unsigned int b = 0; b < BLOCKS; b++)
    {
        fill(buf, b, 0);
        fwrite(buf, 1, SD_BLOCK, f);
    }
    fclose(f);
}

static void file_block(unsigned int block, unsigned char *buf)
{
    FILE *f = fopen(IMAGE, "rb");
    fseek(f, (long)block * SD_BLOCK, SEEK_SET);
    CHECK_EQ(fread(buf, 1, SD_BLOCK, f), SD_BLOCK);
    fclose(f);
}

/* sd1wrsec: CMD24, dummy byte, 0xFE, data, CRC, data response, busy */
static void write_block(unsigned int block, const unsigned char *buf, unsigned int expResp)
{
    CHECK_EQ(command(24, block), 0x00);
    rd();
    xfer(0xFE);
    for (int i = 0; i < SD_BLOCK; i++)
        xfer(buf[i]);
    xfer(0xFF);
    xfer(0xFF);
    unsigned int r = 0xFF;
    for (int i = 0; i <= 100 && (r & 0x1F) != 0x05 && (r & 0x1F) != 0x0D; i++)
        r = rd();
    CHECK_EQ(r & 0x1F, expResp);
    int busy = 0;
    while (rd() != 0xFF && busy < 100)
        busy++;
    CHECK_EQ(busy < 100, 1);
    deselect();
}

static void test_no_card(void)
{
    spi_init(NULL, NULL);
    spi_reset();
    CHECK_EQ(spi_in(SPI_CTRL), 0x01);
    CHECK_EQ(command(0, 0), 0xFF);
}

static void test_init_and_registers(void)
{
    unsigned char buf[SD_BLOCK];

    spi_init(IMAGE, NULL);
    spi_reset();
    /* sd1init: 17 dummy bytes without CS, CMD0, CMD1 */
    deselect();
    for (int i = 0; i < 17; i++)
        CHECK_EQ(xfer(0xFF), 0xFF);
    CHECK_EQ(command(0, 0), 0x01);
    CHECK_EQ(command(17, 0), 0x05);             /* not initialised yet: illegal */
    CHECK_EQ(command(8, 0x1AA), 0x01);          /* R7 echo */
    CHECK_EQ(rd(), 0x00);
    CHECK_EQ(rd(), 0x00);
    CHECK_EQ(rd(), 0x01);
    CHECK_EQ(rd(), 0xAA);
    CHECK_EQ(command(1, 0), 0x00);

    /* CSD v2: SDHC, C_SIZE = blocks / 1024 - 1, the GP calculates C_SIZE << 10 sectors */
    CHECK_EQ(command(9, 0), 0x00);
    CHECK_EQ(read_data(buf, 16), true);
    CHECK_EQ(buf[0] & 0xC0, 0x40);
    CHECK_EQ(((buf[7] & 0x3F) << 16) | (buf[8] << 8) | buf[9], BLOCKS / 1024 - 1);
    CHECK_EQ(buf[15] & 1, 1);
    deselect();

    /* CID: product name at bytes 3..7 */
    CHECK_EQ(command(10, 0), 0x00);
    CHECK_EQ(read_data(buf, 16), true);
    CHECK_EQ(memcmp(buf + 3, "NKCSD", 5), 0);
    deselect();

    /* ACMD41 / CMD58 like a SD driver */
    CHECK_EQ(command(0, 0), 0x01);
    CHECK_EQ(command(55, 0), 0x01);
    CHECK_EQ(command(41, 0x40000000), 0x00);
    CHECK_EQ(command(58, 0), 0x00);
    CHECK_EQ(rd() & 0xC0, 0xC0);                /* power up done, CCS */
    rd(); rd(); rd();
    CHECK_EQ(command(16, 512), 0x00);
    CHECK_EQ(command(16, 1024), 0x40);
    CHECK_EQ(command(13, 0), 0x00);
    CHECK_EQ(rd(), 0x00);
    CHECK_EQ(command(63, 0), 0x04);             /* unknown */
    deselect();
}

static void test_read_write(void)
{
    unsigned char buf[SD_BLOCK], exp[SD_BLOCK];

    /* sd1rdsec: CMD17 with the block number (SDHC) */
    CHECK_EQ(command(17, 5), 0x00);
    CHECK_EQ(read_data(buf, SD_BLOCK), true);
    fill(exp, 5, 0);
    CHECK_EQ(memcmp(buf, exp, SD_BLOCK), 0);
    deselect();
    CHECK_EQ(command(17, BLOCKS), 0x20);        /* out of range */

    /* sd1wrsec: written to the image file */
    fill(exp, 7, 0x55);
    write_block(7, exp, 0x05);
    file_block(7, buf);
    CHECK_EQ(memcmp(buf, exp, SD_BLOCK), 0);
    CHECK_EQ(command(17, 7), 0x00);
    CHECK_EQ(read_data(buf, SD_BLOCK), true);
    CHECK_EQ(memcmp(buf, exp, SD_BLOCK), 0);
    deselect();

    /* CMD18: blocks 10..12, then CMD12 */
    CHECK_EQ(command(18, 10), 0x00);
    for (unsigned int b = 10; b < 13; b++)
    {
        CHECK_EQ(read_data(buf, SD_BLOCK), true);
        fill(exp, b, 0);
        CHECK_EQ(memcmp(buf, exp, SD_BLOCK), 0);
    }
    xfer(0x4C); xfer(0); xfer(0); xfer(0); xfer(0); xfer(0xFF);
    unsigned int r = 0xFF;
    for (int i = 0; i < 1100 && r != 0x00; i++)  /* data bytes of the next block until R1 */
        r = rd();
    CHECK_EQ(r, 0x00);
    while (rd() != 0xFF)
        ;
    CHECK_EQ(command(13, 0), 0x00);             /* card accepts commands again */
    rd();

    /* CMD25: blocks 20, 21, stop token */
    CHECK_EQ(command(25, 20), 0x00);
    for (unsigned int b = 20; b < 22; b++)
    {
        rd();
        xfer(0xFC);
        fill(exp, b, 0xAA);
        for (int i = 0; i < SD_BLOCK; i++)
            xfer(exp[i]);
        xfer(0xFF);
        xfer(0xFF);
        CHECK_EQ(rd() & 0x1F, 0x05);
        while (rd() != 0xFF)
            ;
    }
    xfer(0xFD);
    rd();
    while (rd() != 0xFF)
        ;
    deselect();
    for (unsigned int b = 20; b < 22; b++)
    {
        file_block(b, buf);
        fill(exp, b, 0xAA);
        CHECK_EQ(memcmp(buf, exp, SD_BLOCK), 0);
    }
    file_block(22, buf);
    fill(exp, 22, 0);
    CHECK_EQ(memcmp(buf, exp, SD_BLOCK), 0);
}

static void test_spi(void)
{
    /* deselect aborts an incomplete command */
    spi_out(SPI_CTRL, CTRL_ON | CS0);
    xfer(0x51);
    xfer(0x00);
    deselect();
    CHECK_EQ(command(13, 0), 0x00);
    deselect();

    /* interface disabled (bit 7 = 0): no transfer */
    spi_out(SPI_CTRL, CS0);
    spi_out(SPI_DATA, 0x40);
    CHECK_EQ(g_spi.card[0].cmdLen, 0);

    /* card 1 (bit 6) is not present */
    g_cs = CS1;
    CHECK_EQ(command(0, 0), 0xFF);
    g_cs = CS0;
    CHECK_EQ(g_spi.card[0].selected, false);

    /* reset deselects the cards */
    spi_out(SPI_CTRL, CTRL_ON | CS0);
    spi_reset();
    CHECK_EQ(g_spi.ctrl, 0);
    CHECK_EQ(g_spi.card[0].selected, false);
}

static void test_read_only(void)
{
    unsigned char exp[SD_BLOCK], buf[SD_BLOCK];
    chmod(IMAGE, 0444);
    spi_init(IMAGE, NULL);
    spi_reset();
    if (!g_spi.card[0].readOnly)
    {
        printf("sd_test: read only check skipped (root)\n");
        return;
    }
    CHECK_EQ(command(0, 0), 0x01);
    CHECK_EQ(command(1, 0), 0x00);
    CHECK_EQ(command(9, 0), 0x00);
    CHECK_EQ(read_data(buf, 16), true);
    CHECK_EQ(buf[13] & 0x10, 0x10);             /* TMP_WRITE_PROTECT */
    fill(exp, 30, 0x33);
    write_block(30, exp, 0x0D);
    file_block(30, buf);
    fill(exp, 30, 0);
    CHECK_EQ(memcmp(buf, exp, SD_BLOCK), 0);
}

int main(void)
{
    make_image();
    test_no_card();
    test_init_and_registers();
    test_read_write();
    test_spi();
    test_read_only();
    spi_close();
    chmod(IMAGE, 0644);
    remove(IMAGE);
    printf("sd_test: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
