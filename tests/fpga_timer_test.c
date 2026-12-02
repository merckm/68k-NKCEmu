/*
 * Unit test for the FPGA timer (fpga_timer.c) against Timer.vhd of the Tang Nano SoC:
 * 1 MHz down counter, TOVF + reload at 0 (period = reload + 1 us), IRQ = TOVF and IE.
 */
#include <stdio.h>
#include "fpga_timer.h"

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

#define CTRL 0
#define TRH 1
#define TRL 2

static unsigned int timer_value(void)
{
    return (bus_fpga_timer_in(TRH) << 8) | bus_fpga_timer_in(TRL);
}

static void write16(BYTE ctrl, unsigned int value)
{
    bus_fpga_timer_out(CTRL, ctrl);
    bus_fpga_timer_out(TRH, (BYTE)(value >> 8));
    bus_fpga_timer_out(TRL, (BYTE)value);
}

int main(void)
{
    const uint64_t t0 = 5000000;
    fpga_timer_reset();
    fpga_timer_update(t0);

    /* write mode 10: reload and timer = 999 -> period 1 ms */
    write16(0x04, 999);
    CHECK_EQ(timer_value(), 999);
    bus_fpga_timer_out(CTRL, 0x81);            /* RUN + IE */

    fpga_timer_update(t0 + 500);
    CHECK_EQ(timer_value(), 499);
    CHECK_EQ(fpga_timer_irq(), 0);
    fpga_timer_update(t0 + 999);
    CHECK_EQ(timer_value(), 0);                /* 0 is still counted */
    CHECK_EQ(fpga_timer_irq(), 0);
    fpga_timer_update(t0 + 1000);              /* next tick: TOVF + reload */
    CHECK_EQ(timer_value(), 999);
    CHECK_EQ(fpga_timer_irq(), 1);
    CHECK_EQ(bus_fpga_timer_in(CTRL), 0xC1);

    /* writing CTRL clears TOVF and the interrupt request */
    bus_fpga_timer_out(CTRL, 0x81);
    CHECK_EQ(fpga_timer_irq(), 0);

    /* long gap (e.g. host busy): 10 overflows at once, they are signalled one by one */
    fpga_timer_update(t0 + 1000 + 10 * 1000 + 250);
    CHECK_EQ(timer_value(), 749);
    for (int i = 0; i < 9; i++)
    {
        CHECK_EQ(fpga_timer_irq(), 1);
        bus_fpga_timer_out(CTRL, 0x81);        /* interrupt routine clears TOVF */
    }
    CHECK_EQ(fpga_timer_irq(), 1);
    bus_fpga_timer_out(CTRL, 0x81);
    CHECK_EQ(fpga_timer_irq(), 0);
    fpga_timer_update(t0 + 1000 + 10 * 1000 + 999);
    CHECK_EQ(fpga_timer_irq(), 0);
    fpga_timer_update(t0 + 1000 + 10 * 1000 + 1000);
    CHECK_EQ(fpga_timer_irq(), 1);

    /* IE = 0: TOVF without interrupt */
    bus_fpga_timer_out(CTRL, 0x01);
    bus_fpga_timer_out(CTRL, 0x00);            /* stopping drops pending overflows */
    bus_fpga_timer_out(CTRL, 0x01);
    fpga_timer_update(t0 + 20000);
    CHECK_EQ(bus_fpga_timer_in(CTRL) & 0x40, 0x40);
    CHECK_EQ(fpga_timer_irq(), 0);

    /* RUN = 0: the timer stops, the time while stopped isn't counted */
    bus_fpga_timer_out(CTRL, 0x00);
    const unsigned int stopped = timer_value();
    fpga_timer_update(t0 + 50000);
    CHECK_EQ(timer_value(), stopped);
    bus_fpga_timer_out(CTRL, 0x01);
    fpga_timer_update(t0 + 50010);
    CHECK_EQ(timer_value(), stopped - 10);

    /* write mode 01: timer only, reload unchanged; mode 00: reload only */
    write16(0x02, 0x1234);
    CHECK_EQ(timer_value(), 0x1234);
    write16(0x00, 0x0009);
    CHECK_EQ(timer_value(), 0x1234);
    bus_fpga_timer_out(CTRL, 0x81);
    fpga_timer_update(t0 + 50010 + 0x1234 + 1);  /* reload 9 after the underflow */
    CHECK_EQ(timer_value(), 9);

    /* CTRL bits 5:3 read as 0 */
    bus_fpga_timer_out(CTRL, 0xFE);
    CHECK_EQ(bus_fpga_timer_in(CTRL), 0xC6);

    printf("fpga_timer_test: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
