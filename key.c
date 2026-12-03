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

/**
 * Emulates the KEY interface like the PS/2 keyboard of the Tang Nano SoC
 * (PS2_Decoder.vhd, PS2Keyboard.vhd):
 *  - the physical key (SDL scan code) is translated to the PS/2 scan code (set 2) and decoded
 *    with the table of the FPGA (German layout), incl. the 2 byte codes of the special keys
 *  - the NKC codes go into a FIFO; port 0x68 shows the oldest code (bit 7 = 0: valid),
 *    reading port 0x69 (DIP switches) removes it. Releasing a key has no effect.
 *  - Ctrl+Esc and Ctrl+Alt+Del reset the NKC
 *  - PS/2 RAW mode (ports 0x6A/0x6B, switchable by the FW): make/break codes (set 2) go
 *    directly to the FW, the FW sends commands to the (emulated) keyboard; in RAW mode
 *    there is no NKC code, no Ctrl+Alt+Del reset and no clipboard paste
 * Emulator functions use Alt: Alt+Insert pastes the clipboard (Alt+F1..F4, Alt+F12 see
 * 68k-nkcemu.c, gdp64.c, mouse.c).
 */

#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "nkc.h"
#include "key.h"
#include "config.h"
#include "util.h"
#include "log.h"
#include "key_ps2_table.h"
#include "68k-nkcemu.h"

key g_key;
extern config g_config;

void clipboard_reset()
{
    // free clipoard text if all has benn pasted
    if ( g_key.clipboardText != NULL )
    {
        SDL_free(g_key.clipboardText);
        g_key.clipboardText = NULL;
        g_key.clipboardLength = 0;
        g_key.clipboardOffset = 0;
    }

}

#define KEY_FIFO_SIZE 16
static BYTE fifo[KEY_FIFO_SIZE];
static int fifo_head = 0, fifo_count = 0;

static void fifo_push(BYTE code)
{
    if (fifo_count >= KEY_FIFO_SIZE)
        return;                 /* FIFO full: the code is lost like in the FPGA */
    fifo[(fifo_head + fifo_count) % KEY_FIFO_SIZE] = code & 0x7F;
    fifo_count++;
}

void set_key(BYTE key)
{
    if (key & 0x80)
        fifo_count = 0;
    else
        fifo_push(key);
}

/* SDL scan code -> PS/2 scan code set 2 (bit 8: extended code E0) */
static int ps2_scancode(SDL_Scancode sc)
{
    switch (sc)
    {
    case SDL_SCANCODE_F9: return 0x01;
    case SDL_SCANCODE_F5: return 0x03;
    case SDL_SCANCODE_F3: return 0x04;
    case SDL_SCANCODE_F1: return 0x05;
    case SDL_SCANCODE_F2: return 0x06;
    case SDL_SCANCODE_F12: return 0x07;
    case SDL_SCANCODE_F10: return 0x09;
    case SDL_SCANCODE_F8: return 0x0A;
    case SDL_SCANCODE_F6: return 0x0B;
    case SDL_SCANCODE_F4: return 0x0C;
    case SDL_SCANCODE_TAB: return 0x0D;
    case SDL_SCANCODE_GRAVE: return 0x0E;
    case SDL_SCANCODE_Q: return 0x15;
    case SDL_SCANCODE_1: return 0x16;
    case SDL_SCANCODE_Z: return 0x1A;
    case SDL_SCANCODE_S: return 0x1B;
    case SDL_SCANCODE_A: return 0x1C;
    case SDL_SCANCODE_W: return 0x1D;
    case SDL_SCANCODE_2: return 0x1E;
    case SDL_SCANCODE_C: return 0x21;
    case SDL_SCANCODE_X: return 0x22;
    case SDL_SCANCODE_D: return 0x23;
    case SDL_SCANCODE_E: return 0x24;
    case SDL_SCANCODE_4: return 0x25;
    case SDL_SCANCODE_3: return 0x26;
    case SDL_SCANCODE_SPACE: return 0x29;
    case SDL_SCANCODE_V: return 0x2A;
    case SDL_SCANCODE_F: return 0x2B;
    case SDL_SCANCODE_T: return 0x2C;
    case SDL_SCANCODE_R: return 0x2D;
    case SDL_SCANCODE_5: return 0x2E;
    case SDL_SCANCODE_N: return 0x31;
    case SDL_SCANCODE_B: return 0x32;
    case SDL_SCANCODE_H: return 0x33;
    case SDL_SCANCODE_G: return 0x34;
    case SDL_SCANCODE_Y: return 0x35;
    case SDL_SCANCODE_6: return 0x36;
    case SDL_SCANCODE_M: return 0x3A;
    case SDL_SCANCODE_J: return 0x3B;
    case SDL_SCANCODE_U: return 0x3C;
    case SDL_SCANCODE_7: return 0x3D;
    case SDL_SCANCODE_8: return 0x3E;
    case SDL_SCANCODE_COMMA: return 0x41;
    case SDL_SCANCODE_K: return 0x42;
    case SDL_SCANCODE_I: return 0x43;
    case SDL_SCANCODE_O: return 0x44;
    case SDL_SCANCODE_0: return 0x45;
    case SDL_SCANCODE_9: return 0x46;
    case SDL_SCANCODE_PERIOD: return 0x49;
    case SDL_SCANCODE_SLASH: return 0x4A;
    case SDL_SCANCODE_L: return 0x4B;
    case SDL_SCANCODE_SEMICOLON: return 0x4C;
    case SDL_SCANCODE_P: return 0x4D;
    case SDL_SCANCODE_MINUS: return 0x4E;
    case SDL_SCANCODE_APOSTROPHE: return 0x52;
    case SDL_SCANCODE_LEFTBRACKET: return 0x54;
    case SDL_SCANCODE_EQUALS: return 0x55;
    case SDL_SCANCODE_RETURN: return 0x5A;
    case SDL_SCANCODE_RIGHTBRACKET: return 0x5B;
    case SDL_SCANCODE_BACKSLASH:
    case SDL_SCANCODE_NONUSHASH: return 0x5D;
    case SDL_SCANCODE_NONUSBACKSLASH: return 0x61;
    case SDL_SCANCODE_BACKSPACE: return 0x66;
    case SDL_SCANCODE_KP_1: return 0x69;
    case SDL_SCANCODE_KP_4: return 0x6B;
    case SDL_SCANCODE_KP_7: return 0x6C;
    case SDL_SCANCODE_KP_0: return 0x70;
    case SDL_SCANCODE_KP_PERIOD: return 0x71;
    case SDL_SCANCODE_KP_2: return 0x72;
    case SDL_SCANCODE_KP_5: return 0x73;
    case SDL_SCANCODE_KP_6: return 0x74;
    case SDL_SCANCODE_KP_8: return 0x75;
    case SDL_SCANCODE_ESCAPE: return 0x76;
    case SDL_SCANCODE_F11: return 0x78;
    case SDL_SCANCODE_KP_PLUS: return 0x79;
    case SDL_SCANCODE_KP_3: return 0x7A;
    case SDL_SCANCODE_KP_MINUS: return 0x7B;
    case SDL_SCANCODE_KP_MULTIPLY: return 0x7C;
    case SDL_SCANCODE_KP_9: return 0x7D;
    case SDL_SCANCODE_F7: return 0x83;
    /* extended keys (E0) */
    case SDL_SCANCODE_KP_DIVIDE: return 0x14A;
    case SDL_SCANCODE_KP_ENTER: return 0x15A;
    case SDL_SCANCODE_END: return 0x169;
    case SDL_SCANCODE_LEFT: return 0x16B;
    case SDL_SCANCODE_HOME: return 0x16C;
    case SDL_SCANCODE_INSERT: return 0x170;
    case SDL_SCANCODE_DELETE: return 0x171;
    case SDL_SCANCODE_DOWN: return 0x172;
    case SDL_SCANCODE_RIGHT: return 0x174;
    case SDL_SCANCODE_UP: return 0x175;
    case SDL_SCANCODE_PAGEDOWN: return 0x17A;
    case SDL_SCANCODE_PAGEUP: return 0x17D;
    default: return -1;
    }
}

/*
 Decodes a key press like PS2_Decoder.vhd. Writes up to 2 NKC codes to codes[],
 returns their number, or -1 for a CPU reset (Ctrl+Esc, Ctrl+Alt+Del).
 */
int key_decode(SDL_Scancode sc, Uint16 mod, BYTE codes[2])
{
    int ps2 = ps2_scancode(sc);
    if (ps2 < 0)
        return 0;
    /* AltGr: X11 often reports it as mode switch (ISO_Level3_Shift) instead of right Alt */
    const bool ralt = (mod & (KMOD_RALT | KMOD_MODE)) != 0;
    /* AltGr may come as Ctrl + AltGr (Windows): no Ctrl then */
    const bool ctrl = (mod & KMOD_RCTRL) != 0 || ((mod & KMOD_LCTRL) != 0 && !ralt);
    const bool alt = ralt || (mod & KMOD_LALT) != 0;
    const bool shift = (mod & (KMOD_SHIFT | KMOD_CAPS)) != 0;   /* caps lock is a shift lock */
    const bool numlock = (mod & KMOD_NUM) != 0;
    const bool extended = (ps2 & 0x100) != 0;
    int code = ps2 & 0xFF;
    int addr;
    bool evaluate = false;

    if (code == 0x83)
        code = 0x02;            /* F7: remapped scan code */
    else if (code == 0x78 && !extended)
        code = 0x08;            /* F11 */

    if (extended)
    {
        if (code == 0x4A)
        {
            codes[0] = 0x2F;    /* '/' on the numeric keypad */
            return 1;
        }
        if (code == 0x5A)
            addr = PS2_NORMAL + code;
        else if (code > 0x67 && code < 0x80)
            addr = PS2_NUMERIC + code - 0x68;
        else
            return 0;
    }
    else if (code < 0x68)
    {
        if (ctrl)
        {
            addr = PS2_NORMAL + code;
            evaluate = true;
        }
        else if (shift)
            addr = PS2_SHIFT + code;
        else if (ralt)
            addr = PS2_RALT + code;
        else
            addr = PS2_NORMAL + code;
    }
    else if (code < 0x80)
        addr = (numlock ? PS2_NUMERIC_NUM : PS2_NUMERIC) + code - 0x68;
    else
        return 0;

    int v = ps2_table[addr];
    if (evaluate)
    {
        if (v >= 0x60 && v <= 0x7F)
            v &= 0x1F;          /* e.g. 'h' -> Ctrl-H */
        else if (v < 0x80)
            v = 0;
    }
    if (v < 0x80)
    {
        if (ctrl && !alt && v == 0x1B)
            return -1;
        if (v == 0)
            return 0;
        codes[0] = (BYTE)v;
        return 1;
    }
    if (ctrl && alt && v == 0x89)
        return -1;
    addr = (ctrl ? PS2_SPECIAL_CTRL : PS2_SPECIAL) + ((v & 0x7F) << 1);
    int n = 0;
    if (addr < (int)sizeof(ps2_table) && ps2_table[addr] != 0)
    {
        codes[n++] = ps2_table[addr] & 0x7F;
        if (addr + 1 < (int)sizeof(ps2_table) && ps2_table[addr + 1] != 0)
            codes[n++] = ps2_table[addr + 1] & 0x7F;
    }
    return n;
}

/*
 * PS/2 RAW mode like PS2Keyboard.vhd (ports 0x6A / 0x6B)
 */
#define RAW_FIFO_SIZE 16        /* FPGA FIFO */
#define KBD_BUF_SIZE 32         /* the keyboard buffers while the FPGA inhibits it (FIFO full) */
#define ST_RX       0x80
#define ST_TXERR    0x20
#define ST_PARITY   0x10
#define ST_OVL      0x08
#define ST_TMO      0x04
#define ST_RAW      0x01
#define CTRL_FLUSH  0x80
#define CTRL_IRQ    0x04
#define CTRL_RAW    0x01

static bool raw_mode, raw_irq_en;
static BYTE raw_flags;          /* sticky status flags */
static BYTE raw_fifo[RAW_FIFO_SIZE];
static int raw_head, raw_count;
static BYTE raw_last;           /* last byte read from 0x6B (FPGA keeps it) */

/* emulated keyboard */
static BYTE kbd_buf[KBD_BUF_SIZE];
static int kbd_head, kbd_count;
static BYTE kbd_param_cmd;      /* command waiting for its parameter (ED, F3, F0) */
static BYTE kbd_last_sent;      /* for the resend command FE */
static bool kbd_scanning;       /* F4 / F5 */
static BYTE kbd_set;            /* scan code set (only set 2 is emulated) */

/* keyboard -> FPGA: the FIFO takes bytes while not full, the rest waits in the keyboard */
static void kbd_flush(void)
{
    while (kbd_count > 0 && raw_count < RAW_FIFO_SIZE)
    {
        raw_fifo[(raw_head + raw_count) % RAW_FIFO_SIZE] = kbd_buf[kbd_head];
        raw_count++;
        kbd_head = (kbd_head + 1) % KBD_BUF_SIZE;
        kbd_count--;
    }
}

static void kbd_send(BYTE b)
{
    if (kbd_count >= KBD_BUF_SIZE)
    {
        raw_flags |= ST_OVL;    /* keyboard buffer overrun: byte lost */
        return;
    }
    kbd_buf[(kbd_head + kbd_count) % KBD_BUF_SIZE] = b;
    kbd_count++;
    if (b != 0xFE)
        kbd_last_sent = b;
    kbd_flush();
}

static void kbd_defaults(void)
{
    kbd_param_cmd = 0;
    kbd_scanning = true;
    kbd_set = 2;
}

/* host -> keyboard: answers like a PS/2 keyboard */
static void kbd_command(BYTE b)
{
    if (kbd_param_cmd != 0 && b < 0xED)
    {
        if (kbd_param_cmd == 0xED)
            log_info("PS/2 RAW: keyboard LEDs %02X", b & 7);
        else if (kbd_param_cmd == 0xF0)
        {
            if (b == 0)
            {
                kbd_send(0xFA);
                kbd_send(kbd_set);
                kbd_param_cmd = 0;
                return;
            }
            if (b != 2)
                log_warn("PS/2 RAW: scan code set %d requested, only set 2 is emulated", b);
        }
        kbd_param_cmd = 0;
        kbd_send(0xFA);
        return;
    }
    kbd_param_cmd = 0;
    switch (b)
    {
    case 0xED:                  /* set LEDs */
    case 0xF3:                  /* typematic rate / delay */
    case 0xF0:                  /* scan code set */
        kbd_param_cmd = b;
        kbd_send(0xFA);
        break;
    case 0xEE:                  /* echo */
        kbd_send(0xEE);
        break;
    case 0xF2:                  /* read ID */
        kbd_send(0xFA);
        kbd_send(0xAB);
        kbd_send(0x83);
        break;
    case 0xF4:                  /* enable scanning */
        kbd_scanning = true;
        kbd_send(0xFA);
        break;
    case 0xF5:                  /* disable scanning, defaults */
        kbd_defaults();
        kbd_scanning = false;
        kbd_send(0xFA);
        break;
    case 0xF6:                  /* defaults */
        kbd_defaults();
        kbd_send(0xFA);
        break;
    case 0xFE:                  /* resend */
        kbd_send(kbd_last_sent);
        break;
    case 0xFF:                  /* reset, self test passed */
        kbd_defaults();
        kbd_count = 0;
        kbd_send(0xFA);
        kbd_send(0xAA);
        break;
    default:
        if (b >= 0xF7)
            kbd_send(0xFA);     /* set 3 key type commands: accepted */
        else
            kbd_send(0xFE);     /* invalid command */
        break;
    }
}

static void raw_set_mode(bool raw)
{
    if (raw == raw_mode)
        return;
    raw_mode = raw;
    /* the FPGA clears the FIFO on a mode switch */
    raw_head = raw_count = 0;
    fifo_head = fifo_count = 0;
    kbd_head = kbd_count = 0;
    /* RAW -> ASCII: the FPGA initialises the keyboard again (F3 00, F4, ED) */
    kbd_defaults();
    log_info("PS/2 keyboard: %s mode", raw ? "RAW" : "ASCII");
}

bool key_raw_mode(void)
{
    return raw_mode;
}

bool key_irq(void)
{
    return raw_mode && raw_irq_en && raw_count > 0;
}

BYTE key_p6a_in(void)
{
    const BYTE status = (raw_mode && raw_count > 0 ? ST_RX : 0) | raw_flags | (raw_mode ? ST_RAW : 0);
    raw_flags = 0;              /* sticky flags are cleared by reading */
    return status;
}

void key_p6a_out(BYTE b)
{
    raw_irq_en = (b & CTRL_IRQ) != 0;
    if (b & CTRL_FLUSH)
    {
        raw_head = raw_count = 0;
        fifo_head = fifo_count = 0;
    }
    raw_set_mode((b & CTRL_RAW) != 0);
    kbd_flush();
}

BYTE key_p6b_in(void)
{
    if (!raw_mode)
        return 0x00;
    if (raw_count > 0)
    {
        raw_last = raw_fifo[raw_head];
        raw_head = (raw_head + 1) % RAW_FIFO_SIZE;
        raw_count--;
        kbd_flush();
    }
    return raw_last;
}

void key_p6b_out(BYTE b)
{
    if (!raw_mode)
    {
        raw_flags |= ST_TXERR;  /* the send path belongs to the FPGA in ASCII mode */
        return;
    }
    kbd_command(b);
}

/*
 Make (release = false) or break code (set 2) of a key, returns the number of bytes,
 0 for an unknown key. Pause has no break code.
 */
int key_raw_scancode(SDL_Scancode sc, BYTE out[8], bool release)
{
    int code;
    switch (sc)
    {
    case SDL_SCANCODE_LSHIFT: code = 0x12; break;
    case SDL_SCANCODE_RSHIFT: code = 0x59; break;
    case SDL_SCANCODE_LCTRL: code = 0x14; break;
    case SDL_SCANCODE_RCTRL: code = 0x114; break;
    case SDL_SCANCODE_LALT: code = 0x11; break;
    case SDL_SCANCODE_RALT:
    case SDL_SCANCODE_MODE: code = 0x111; break;        /* AltGr (X11: mode switch) */
    case SDL_SCANCODE_LGUI: code = 0x11F; break;
    case SDL_SCANCODE_RGUI: code = 0x127; break;
    case SDL_SCANCODE_APPLICATION: code = 0x12F; break;
    case SDL_SCANCODE_CAPSLOCK: code = 0x58; break;
    case SDL_SCANCODE_NUMLOCKCLEAR: code = 0x77; break;
    case SDL_SCANCODE_SCROLLLOCK: code = 0x7E; break;
    case SDL_SCANCODE_PRINTSCREEN:
        if (release)
        {
            const BYTE b[] = {0xE0, 0xF0, 0x7C, 0xE0, 0xF0, 0x12};
            memcpy(out, b, sizeof(b));
            return sizeof(b);
        }
        else
        {
            const BYTE b[] = {0xE0, 0x12, 0xE0, 0x7C};
            memcpy(out, b, sizeof(b));
            return sizeof(b);
        }
    case SDL_SCANCODE_PAUSE:
        if (release)
            return 0;
        else
        {
            const BYTE b[] = {0xE1, 0x14, 0x77, 0xE1, 0xF0, 0x14, 0xF0, 0x77};
            memcpy(out, b, sizeof(b));
            return sizeof(b);
        }
    default:
        code = ps2_scancode(sc);
        if (code < 0)
            return 0;
        break;
    }
    int n = 0;
    if (code & 0x100)
        out[n++] = 0xE0;
    if (release)
        out[n++] = 0xF0;
    out[n++] = (BYTE)code;
    return n;
}

static void raw_key_event(SDL_Event *event)
{
    if (!kbd_scanning)
        return;
    BYTE b[8];
    const int n = key_raw_scancode(event->key.keysym.scancode, b, event->type == SDL_KEYUP);
    for (int i = 0; i < n; i++)
        kbd_send(b[i]);
}

/*
 * KEY functions
 */
BYTE key_p68_in()
{
    if (raw_mode)
        return 0x80;            /* RAW mode: no NKC codes */

    // free clipoard text if all has benn pasted
    if ( (g_key.clipboardText != NULL)
         &&
         (g_key.clipboardOffset >= g_key.clipboardLength) )
    {
		clipboard_reset();
    }

    /* check if clipboard text can still be pasted */
    if (g_key.clipboardOffset < g_key.clipboardLength)
    {
        BYTE ret = g_key.clipboardText[g_key.clipboardOffset];
        // We will increase the offset when we receive a strobe reset
        if (ret == 0x0A)     // Ignore LF as it is Ctrl-J
        {
            g_key.clipboardOffset++;    // Here we will need to increase the offset
            ret = 0x80;
        }
        return ret;
    }

    /* oldest code of the FIFO, bit 7 = 1: no key */
    g_key.keyReg68 = fifo_count > 0 ? fifo[fifo_head] : 0x80;
	return g_key.keyReg68;
}

void key_p68_out(BYTE b)
{
    log_warn("Key output not supported");
	return; /* no output on key ports */
}

BYTE key_p69_in()
{
    /* Increment clipboard offset on strob bit reset */
    if (raw_mode)
        ;                       /* RAW mode: reading the DIP switches is no ACK */
    else if (g_key.clipboardOffset < g_key.clipboardLength)
    {
        g_key.clipboardOffset++;
    }
    else if (fifo_count > 0)
    {
        /* the code has been read: next one */
        fifo_head = (fifo_head + 1) % KEY_FIFO_SIZE;
        fifo_count--;
    }

	g_key.keyReg68 = 0x80;
	return g_key.keyReg69; /* return DIP switch settings */
}

void key_p69_out(BYTE b)
{
	return; /* no output on key DIP ports */
}

void key_event(SDL_Event* event)
{
    if (event->type != SDL_KEYDOWN && event->type != SDL_KEYUP)
        return;

    const SDL_Keycode sym = event->key.keysym.sym;
    Uint16 mod = event->key.keysym.mod;
    if (raw_mode)
    {
        /* emulator functions (Alt+F1..F4, Alt+Insert, Alt+F12) are not passed to the NKC */
        if ((mod & KMOD_ALT) && (sym == SDLK_F1 || sym == SDLK_F2 || sym == SDLK_F3 ||
                                 sym == SDLK_F4 || sym == SDLK_F12 || sym == SDLK_INSERT))
            return;
        raw_key_event(event);
        return;
    }
    if (event->type != SDL_KEYDOWN)
        return;                 /* releasing a key has no effect (FPGA, ASCII mode) */

    /* AltGr key held but not reported as modifier (depends on the X11 keyboard mapping) */
    const Uint8 *state = SDL_GetKeyboardState(NULL);
    if (state[SDL_SCANCODE_RALT] || state[SDL_SCANCODE_MODE])
        mod |= KMOD_RALT;
    if (mod & KMOD_ALT)
    {
        /* emulator functions: Alt+Insert pastes the clipboard, Alt+F1..F4 / F12 elsewhere */
        if (sym == SDLK_INSERT)
        {
            if (SDL_HasClipboardText() == SDL_TRUE)
            {
                if (g_key.clipboardText != NULL)
                    SDL_free(g_key.clipboardText);
                g_key.clipboardText = SDL_GetClipboardText();
                g_key.clipboardLength = strlen(g_key.clipboardText);
                g_key.clipboardOffset = 0;
            }
            return;
        }
        if (sym == SDLK_F1 || sym == SDLK_F2 || sym == SDLK_F3 || sym == SDLK_F4 || sym == SDLK_F12)
            return;
    }

    BYTE codes[2];
    const int n = key_decode(event->key.keysym.scancode, mod, codes);
    if (n < 0)
    {
        log_info("Keyboard reset (Ctrl+Esc / Ctrl+Alt+Del)");
        nkc_reset();
        return;
    }
    for (int i = 0; i < n; i++)
        fifo_push(codes[i]);
}

void key_reset()
{
	g_key.keyReg68 = 0x80; /* reset status to no key pressed */
    fifo_head = fifo_count = 0;
    raw_mode = false;
    raw_irq_en = false;
    raw_flags = 0;
    raw_head = raw_count = 0;
    raw_last = 0;
    kbd_head = kbd_count = 0;
    kbd_last_sent = 0xAA;
    kbd_defaults();
    g_key.keyReg69 = g_config.keyDILSwitches; /* DIL settings from config */
	clipboard_reset();
	return;
}
