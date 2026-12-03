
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

#ifndef HEADER__KEY
#define HEADER__KEY

#include <stdbool.h>
#include "nkc.h"

typedef struct
{
    BYTE keyReg68; /* Status */
    BYTE keyReg69; /* DIL settings */

    char *clipboardText;
    size_t clipboardLength;
    size_t clipboardOffset;
} key;

#ifdef __cplusplus
extern "C"
{
#endif

    typedef unsigned short WORD; /* 16 bit unsigned */
    typedef unsigned char BYTE;  /* 8 bit unsigned */

    // BYTE keyReg68 = 0x80; /* initialize with a value which has bit 7 set */
    // BYTE keyReg69 = 0xE7; /* DIL settings, here standard is used */

    BYTE key_p68_in();
    void key_p68_out(BYTE data);
    BYTE key_p69_in();
    void key_p69_out(BYTE data);
    BYTE key_p6a_in(void);              /* PS/2 RAW mode: status */
    void key_p6a_out(BYTE data);        /* PS/2 RAW mode: control */
    BYTE key_p6b_in(void);              /* PS/2 RAW mode: byte from the keyboard */
    void key_p6b_out(BYTE data);        /* PS/2 RAW mode: byte to the keyboard */
    bool key_irq(void);                 /* level 5 interrupt request (RAW mode, RX, enabled) */
    bool key_raw_mode(void);
    int key_raw_scancode(SDL_Scancode sc, BYTE out[8], bool release);
    void key_reset();
    void key_event(SDL_Event *event);
    int key_decode(SDL_Scancode sc, Uint16 mod, BYTE codes[2]);

#ifdef __cplusplus
}
#endif

#endif /* HEADER__KEY */