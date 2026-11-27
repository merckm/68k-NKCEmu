
/**************************************************************************************
 *   Copyright (C) 2023,2024 by Martin Merck, Andreas Voggeneder                      *
 *   martin.merck@gmx.de                                                              *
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
 Timer of the Tang Nano SoC (Timer.vhd), ports 0xF4..0xF6:
   0xF4 CTRL: bit 0 RUN, bits 2:1 write mode (00 reload, 01 timer, 10 both),
              bit 6 TOVF (timer overflow, cleared by writing CTRL), bit 7 IE
   0xF5 high byte (latched), 0xF6 low byte (writes the 16 bit value / reads the timer)
 The 16 bit timer counts down with 1 MHz; at 0 TOVF is set and the reload value is loaded,
 i.e. the period is (reload + 1) us. IRQ (level 5) = TOVF and IE.

 The time base is the real time of the host (in us), so the timer runs at the right speed
 independent of the speed of the CPU emulation. fpga_timer_update() is called from the CPU
 loop with the current time; all accesses happen in the CPU thread.
 If the host stalls, several periods can elapse before the interrupt routine runs. These
 overflows are kept as pending and TOVF is set again right after it has been cleared, so the
 number of interrupts matches the real time (the FPGA never loses ticks either).
 */
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include "fpga_timer.h"

#define CTRL_OFS_ADDR  0u   // 0xF4
#define TRH_OFS_ADDR   1u   // 0xF5
#define TRL_OFS_ADDR   2u   // 0xF6

// CTRL-Register bitfields
#define CTRL_RUN_MASK  0x01u
#define CTRL_WRM_MASK  0x06u
#define CTRL_WRM_OFS   1u
#define CTRL_TOVF_MASK 0x40u
#define CTRL_IE_MASK   0x80u
#define CTRL_READ_MASK 0xC7u   /* bits 5:3 read as 0 */

static fpga_timer_registers regs = {0};
static BYTE temp = 0;               /* latched high byte */
static uint64_t last_us = 0;        /* time of the last update */
static unsigned int pending = 0;    /* overflows not yet signalled by TOVF */
#define MAX_PENDING 1000u
static bool time_valid = false;

/* Count down by the time elapsed since the last update */
static void advance(uint64_t now_us)
{
    if (!time_valid || now_us < last_us)
    {
        last_us = now_us;
        time_valid = true;
        return;
    }
    uint64_t ticks = now_us - last_us;
    last_us = now_us;
    if (!(regs.ctrl & CTRL_RUN_MASK) || ticks == 0)
        return;

    if (ticks <= regs.timer)
    {
        regs.timer -= (uint16_t)ticks;
        return;
    }
    /* the tick after reaching 0 sets TOVF and loads the reload value */
    ticks -= (uint64_t)regs.timer + 1;
    const uint64_t period = (uint64_t)regs.reload + 1;
    regs.timer = (uint16_t)(regs.reload - (ticks % period));
    uint64_t overflows = 1 + ticks / period;
    if (!(regs.ctrl & CTRL_TOVF_MASK))
    {
        regs.ctrl |= CTRL_TOVF_MASK;
        overflows--;
    }
    pending = (pending + overflows > MAX_PENDING) ? MAX_PENDING : pending + (unsigned int)overflows;
}

void fpga_timer_reset(void)
{
    regs.ctrl = 0;
    regs.timer = 0;
    regs.reload = 0;
    temp = 0;
    pending = 0;
    time_valid = false;
}

void fpga_timer_update(uint64_t now_us)
{
    advance(now_us);
}

bool fpga_timer_irq(void)
{
    return (regs.ctrl & CTRL_TOVF_MASK) && (regs.ctrl & CTRL_IE_MASK);
}

// Read-access
BYTE bus_fpga_timer_in(const BYTE ofs)
{
    switch (ofs)
    {
    case CTRL_OFS_ADDR:
        return regs.ctrl & CTRL_READ_MASK;
    case TRH_OFS_ADDR:
        return (regs.timer >> 8) & 0xFF;
    case TRL_OFS_ADDR:
        return regs.timer & 0xFF;
    default:
        return 0;
    }
}

// Write Access
void bus_fpga_timer_out(const BYTE ofs, const BYTE data)
{
    switch (ofs)
    {
    case CTRL_OFS_ADDR:
        regs.ctrl = data;
        if (!(data & CTRL_RUN_MASK))
            pending = 0;
        else if (!(data & CTRL_TOVF_MASK) && pending > 0)
        {
            /* TOVF cleared: signal the next overflow that occurred meanwhile */
            pending--;
            regs.ctrl |= CTRL_TOVF_MASK;
        }
        break;
    case TRH_OFS_ADDR:
        temp = data;
        break;
    case TRL_OFS_ADDR:
    {
        const unsigned int wrm = (regs.ctrl & CTRL_WRM_MASK) >> CTRL_WRM_OFS;
        const uint16_t value = (uint16_t)(((uint16_t)temp << 8) | data);
        if (wrm == 0 || wrm == 2)
            regs.reload = value;
        if (wrm == 1 || wrm == 2)
            regs.timer = value;     /* the prescaler restarts: counting starts now */
        break;
    }
    default:
        break;
    }
}
