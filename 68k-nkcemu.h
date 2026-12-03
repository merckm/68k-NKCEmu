/**************************************************************************************
 *   Copyright (C) 2023,2024 by Martin Merck                                          *
 *   martin.merck@gmx.de                                                              *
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

#ifndef SIM__HEADER
#define SIM__HEADER

/* IO port numbers (the address decoding for 68008 / 68000 is in ioaddr.h) */

/* Simulated NKC hardware components
 * Key, GDP64K, COL256, Flo2, CAS, Promer, IOE, Cent, Uhr, Bankboot, Sound
 */
#define IOE_PORT_A 0x30       // IOE Port A
#define IOE_PORT_B 0x31       // IOE Port B
#define SOUND_ADR 0x40        // sound address register
#define SOUND_DATA 0x41       // sound data register
#define SOUND_JADOS_ADR 0x50  // sound address register for JADOS
#define SOUND_JADOS_DATA 0x51 // sound data register for JADOS
#define CENT_DAT 0x48         // Cent data register
#define CENT_IN 0x49          // Cent command/status register
#define CENT_STB 0x49         // Cent read strobe = command/status register
#define KEY_DATA 0x68         // Key status/data keyboard register
#define KEY_DIP 0x69          // Key data DIP switches register
#define KEY_CTRL 0x6A         // PS/2 RAW mode: control / status register (Tang Nano SoC)
#define KEY_RAW 0x6B          // PS/2 RAW mode: byte from / to the keyboard
#define GDP_PAGE 0x60         // GDP page register
#define GDP_SCROLL 0x61       // GDP HardscrolL) register
#define GDP_CMD 0x70          // Basis of GDP registers
#define PROM_DAT 0x80         // Promer data register
#define PROM_A1 0x81          // Promer address LSB register
#define PROM_A2 0x82          // Promer address MSB register
#define MOUSE_BASE 0x88
#define MOUSE_KEY 0x8B        // Mouse Key
#define MOUSE_DOWN 0x8C       // Mouse Down register
#define MOUSE_UP 0x8D         // Mouse Up register
#define MOUSE_RIGHT 0x8E      // Mouse Right register
#define MOUSE_LEFT 0x8F      // Mouse left register
#define COLOR_A0 0xA0         // Forground COLOR used by GRUND
#define COLOR_A1 0xA1         // Background COLOR used by GRUND
#define COLOR_CLUT_ADDR 0xA4  // GDP color extension: CLUT address
#define COLOR_CLUT_HIGH 0xA5  // GDP color extension: CLUT data high (red)
#define COLOR_CLUT_LOW 0xA6   // GDP color extension: CLUT data low (blue), stores entry
#define COLOR_CLUT_MED 0xA7   // GDP color extension: CLUT data med (green)
#define FLO2_CMD 0xC0         // FLO2 Command/status register
#define FLO2_TRACK 0xC1       // FLO2 Track register
#define FLO2_SECT 0xC2        // FLO2 Sector register
#define FLO2_DATA 0xC3        // FLO2 Data register
#define FLO2_ADDI 0xC4        // FLO2 Zusatz register
#define BANKBOOT 0xC8         // BankBoot register
#define CAS_CMD 0xCA          // Cas command/status register
#define CAS_DATA 0xCB         // Cas data register
#define COL_ADDR 0xCC         // Col256 address register
#define COL_DATA 0xCD         // Col256 data register
#define COL_PAGE 0xCE         // Col256 memory page selection
#define COL_JADOS_ADDR 0xAC         // Col256 address register
#define COL_JADOS_DATA 0xAD         // Col256 data register
#define COL_JADOS_PAGE 0xAE         // Col256 memory page selection
#define UHR_DATA 0xFE         // Uhr serial port bits
#define SER_DATA  0xF0           // SER RX/TX data
#define SER_STATUS 0xF1           // SER Status Register
#define SER_COMMAND 0xF2          // SER Command Register
#define SER_CONTROL 0xF3          // SER Control Register
#define FPGA_TIMER_BASE 0xF4   // FPGA-Timer
#define FPGA_TIMER_CTRL 0xF4   // FPGA-Timer control register
#define FPGA_TIMER_TRH 0xF5   // FPGA-Timer timer/reload register high
#define FPGA_TIMER_TRL 0xF6   // FPGA-Timer timer/reload register low
#define UNKNOWN 0xFF          // used during memory scan, will ignore

/* ROM and RAM sizes */
#define MAX_BBROM 0x001fff // 8 KB ROM

#ifdef __cplusplus
extern "C"
{
#endif

    void nkc_reset(void);
    unsigned int cpu_read_byte(unsigned int address);
    unsigned int cpu_read_word(unsigned int address);
    unsigned int cpu_read_long(unsigned int address);
    void cpu_write_byte(unsigned int address, unsigned int value);
    void cpu_write_word(unsigned int address, unsigned int value);
    void cpu_write_long(unsigned int address, unsigned int value);
    void cpu_pulse_reset(void);
    void cpu_set_fc(unsigned int fc);
    void cpu_instr_callback(int pc);
    int cpu_irq_ack(int level);
    void toggle_trace();

#ifdef __cplusplus
}
#endif

#endif /* SIM__HEADER */
