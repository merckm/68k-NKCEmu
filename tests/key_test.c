/* Unit test for the keyboard decoder (key.c) against PS2_Decoder.vhd of the Tang Nano SoC */
#include <stdio.h>
#include <stdbool.h>
#include "key.h"
#include "memmap.h"

extern bool g_cpu68000;
unsigned int cpu_read_byte(unsigned int address);
void cpu_write_byte(unsigned int address, unsigned int value);

static int failures = 0;

static void check(const char *name, SDL_Scancode sc, Uint16 mod, int n, int c0, int c1)
{
    BYTE codes[2] = {0, 0};
    const int r = key_decode(sc, mod, codes);
    if (r != n || (n > 0 && codes[0] != c0) || (n > 1 && codes[1] != c1))
    {
        printf("%s: got n=%d %02X %02X, expected n=%d %02X %02X\n", name, r, codes[0], codes[1], n, c0, c1);
        failures++;
    }
}

static void expect(const char *name, bool cond)
{
    if (!cond)
    {
        printf("%s: FAIL\n", name);
        failures++;
    }
}

static void press(SDL_Scancode sc, bool down)
{
    SDL_Event e = {0};
    e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    e.key.keysym.scancode = sc;
    key_event(&e);
}

/* reads n bytes from port 0x6B and compares them */
static void raw_expect(const char *name, const BYTE *bytes, int n)
{
    for (int i = 0; i < n; i++)
    {
        const BYTE st = key_p6a_in();
        const BYTE b = key_p6b_in();
        if (!(st & 0x80) || b != bytes[i])
        {
            printf("%s: byte %d: status %02X data %02X, expected %02X\n", name, i, st, b, bytes[i]);
            failures++;
            return;
        }
    }
    if (key_p6a_in() & 0x80)
    {
        printf("%s: more bytes than expected\n", name);
        failures++;
    }
}

/* PS/2 RAW mode like PS2Keyboard.vhd (ports 0x6A / 0x6B) */
static void test_raw(void)
{
    key_reset();
    expect("ASCII: status 00", key_p6a_in() == 0x00);
    key_p6b_out(0xEE);
    expect("ASCII: 0x6B write -> TX error", key_p6a_in() == 0x20);
    expect("ASCII: TX error cleared by reading", key_p6a_in() == 0x00);
    expect("ASCII: 0x6B reads 00", key_p6b_in() == 0x00);

    /* 68000 IO addresses: port 0x6A = $FFFFFED4, 0x6B = $FFFFFED6 */
    g_cpu68000 = true;
    cpu_write_byte(0xFFFFFED4, 0x01);
    expect("RAW via $FFFFFED4", cpu_read_byte(0xFFFFFED4) == 0x01);
    expect("RAW: 0x68 = no key", key_p68_in() == 0x80);

    press(SDL_SCANCODE_A, true);
    press(SDL_SCANCODE_A, false);
    expect("RAW: 0x6B via $FFFFFED6", cpu_read_byte(0xFFFFFED6) == 0x1C);
    raw_expect("RAW: a break", (const BYTE[]){0xF0, 0x1C}, 2);
    expect("RAW: 0x68 still no key", key_p68_in() == 0x80);

    press(SDL_SCANCODE_UP, true);
    press(SDL_SCANCODE_UP, false);
    raw_expect("RAW: cursor up", (const BYTE[]){0xE0, 0x75, 0xE0, 0xF0, 0x75}, 5);
    press(SDL_SCANCODE_RALT, true);
    press(SDL_SCANCODE_LSHIFT, true);
    press(SDL_SCANCODE_LSHIFT, false);
    raw_expect("RAW: AltGr, Shift", (const BYTE[]){0xE0, 0x11, 0x12, 0xF0, 0x12}, 5);
    press(SDL_SCANCODE_RALT, false);
    raw_expect("RAW: AltGr break", (const BYTE[]){0xE0, 0xF0, 0x11}, 3);
    press(SDL_SCANCODE_PRINTSCREEN, true);
    raw_expect("RAW: PrintScreen", (const BYTE[]){0xE0, 0x12, 0xE0, 0x7C}, 4);
    press(SDL_SCANCODE_PAUSE, true);
    press(SDL_SCANCODE_PAUSE, false);
    raw_expect("RAW: Pause", (const BYTE[]){0xE1, 0x14, 0x77, 0xE1, 0xF0, 0x14, 0xF0, 0x77}, 8);

    /* Ctrl+Alt+Del: no reset in RAW mode, the FW gets the codes */
    press(SDL_SCANCODE_LCTRL, true);
    press(SDL_SCANCODE_LALT, true);
    press(SDL_SCANCODE_DELETE, true);
    raw_expect("RAW: Ctrl+Alt+Del", (const BYTE[]){0x14, 0x11, 0xE0, 0x71}, 4);
    expect("RAW: still RAW mode (no reset)", key_p6a_in() == 0x01);
    press(SDL_SCANCODE_DELETE, false);
    press(SDL_SCANCODE_LALT, false);
    press(SDL_SCANCODE_LCTRL, false);
    raw_expect("RAW: Ctrl+Alt+Del release", (const BYTE[]){0xE0, 0xF0, 0x71, 0xF0, 0x11, 0xF0, 0x14}, 7);

    /* keyboard commands */
    key_p6b_out(0xED);
    key_p6b_out(0x07);
    raw_expect("RAW: ED 07", (const BYTE[]){0xFA, 0xFA}, 2);
    key_p6b_out(0xEE);
    raw_expect("RAW: echo", (const BYTE[]){0xEE}, 1);
    key_p6b_out(0xFE);
    raw_expect("RAW: resend", (const BYTE[]){0xEE}, 1);
    key_p6b_out(0xF2);
    raw_expect("RAW: read ID", (const BYTE[]){0xFA, 0xAB, 0x83}, 3);
    key_p6b_out(0xF0);
    key_p6b_out(0x00);
    raw_expect("RAW: get scan code set", (const BYTE[]){0xFA, 0xFA, 0x02}, 3);
    key_p6b_out(0xFF);
    raw_expect("RAW: reset", (const BYTE[]){0xFA, 0xAA}, 2);
    key_p6b_out(0x01);
    raw_expect("RAW: invalid command", (const BYTE[]){0xFE}, 1);
    key_p6b_out(0xF5);
    press(SDL_SCANCODE_A, true);
    raw_expect("RAW: scanning disabled", (const BYTE[]){0xFA}, 1);
    key_p6b_out(0xF4);
    press(SDL_SCANCODE_A, false);
    raw_expect("RAW: scanning enabled", (const BYTE[]){0xFA, 0xF0, 0x1C}, 3);

    /* FIFO full: the keyboard buffers, nothing is lost */
    for (int i = 0; i < 10; i++)
        press(SDL_SCANCODE_UP, true);         /* typematic: 20 bytes */
    expect("FIFO: no overflow", (key_p6a_in() & 0x08) == 0);
    BYTE typematic[20];
    for (int i = 0; i < 20; i++)
        typematic[i] = (i & 1) ? 0x75 : 0xE0;
    raw_expect("FIFO: typematic", typematic, 20);
    press(SDL_SCANCODE_UP, false);
    raw_expect("FIFO: cursor up break", (const BYTE[]){0xE0, 0xF0, 0x75}, 3);

    /* interrupt */
    key_p6a_out(0x05);
    expect("IRQ: none without data", !key_irq());
    press(SDL_SCANCODE_B, true);
    expect("IRQ: data available", key_irq());
    raw_expect("IRQ: b", (const BYTE[]){0x32}, 1);
    expect("IRQ: gone after reading", !key_irq());

    /* back to ASCII */
    press(SDL_SCANCODE_B, true);
    key_p6a_out(0x00);
    expect("ASCII: status 00 again, FIFO cleared", key_p6a_in() == 0x00 && !key_irq());
    press(SDL_SCANCODE_A, true);
    press(SDL_SCANCODE_A, false);
    expect("ASCII: 0x68 = a", key_p68_in() == 'a');
    key_p69_in();
    expect("ASCII: key removed", key_p68_in() == 0x80);
    key_reset();
}

/* RAW mode: letters, digits and keypad digits must send the standard set 2 codes (positional,
   like a real PS/2 keyboard; the German layout is done by the FW: physical Z = German Y) */
static void test_raw_alnum(void)
{
    static const struct { SDL_Scancode sc; BYTE code; } t[] = {
        {SDL_SCANCODE_A, 0x1C}, {SDL_SCANCODE_B, 0x32}, {SDL_SCANCODE_C, 0x21}, {SDL_SCANCODE_D, 0x23},
        {SDL_SCANCODE_E, 0x24}, {SDL_SCANCODE_F, 0x2B}, {SDL_SCANCODE_G, 0x34}, {SDL_SCANCODE_H, 0x33},
        {SDL_SCANCODE_I, 0x43}, {SDL_SCANCODE_J, 0x3B}, {SDL_SCANCODE_K, 0x42}, {SDL_SCANCODE_L, 0x4B},
        {SDL_SCANCODE_M, 0x3A}, {SDL_SCANCODE_N, 0x31}, {SDL_SCANCODE_O, 0x44}, {SDL_SCANCODE_P, 0x4D},
        {SDL_SCANCODE_Q, 0x15}, {SDL_SCANCODE_R, 0x2D}, {SDL_SCANCODE_S, 0x1B}, {SDL_SCANCODE_T, 0x2C},
        {SDL_SCANCODE_U, 0x3C}, {SDL_SCANCODE_V, 0x2A}, {SDL_SCANCODE_W, 0x1D}, {SDL_SCANCODE_X, 0x22},
        {SDL_SCANCODE_Y, 0x35}, {SDL_SCANCODE_Z, 0x1A},
        {SDL_SCANCODE_1, 0x16}, {SDL_SCANCODE_2, 0x1E}, {SDL_SCANCODE_3, 0x26}, {SDL_SCANCODE_4, 0x25},
        {SDL_SCANCODE_5, 0x2E}, {SDL_SCANCODE_6, 0x36}, {SDL_SCANCODE_7, 0x3D}, {SDL_SCANCODE_8, 0x3E},
        {SDL_SCANCODE_9, 0x46}, {SDL_SCANCODE_0, 0x45},
        {SDL_SCANCODE_KP_1, 0x69}, {SDL_SCANCODE_KP_2, 0x72}, {SDL_SCANCODE_KP_3, 0x7A},
        {SDL_SCANCODE_KP_4, 0x6B}, {SDL_SCANCODE_KP_5, 0x73}, {SDL_SCANCODE_KP_6, 0x74},
        {SDL_SCANCODE_KP_7, 0x6C}, {SDL_SCANCODE_KP_8, 0x75}, {SDL_SCANCODE_KP_9, 0x7D},
        {SDL_SCANCODE_KP_0, 0x70},
    };
    key_reset();
    key_p6a_out(0x01);
    for (size_t i = 0; i < sizeof(t) / sizeof(t[0]); i++)
    {
        char name[32];
        snprintf(name, sizeof(name), "RAW alnum %s", SDL_GetScancodeName(t[i].sc));
        press(t[i].sc, true);
        press(t[i].sc, false);
        raw_expect(name, (const BYTE[]){t[i].code, 0xF0, t[i].code}, 3);
    }
    key_reset();
}

int main(void)
{
    test_raw();
    test_raw_alnum();
    check("Backspace", SDL_SCANCODE_BACKSPACE, 0, 1, 0x7F, 0);
    check("Delete", SDL_SCANCODE_DELETE, 0, 1, 0x07, 0);
    check("Insert", SDL_SCANCODE_INSERT, 0, 1, 0x16, 0);
    check("Home", SDL_SCANCODE_HOME, 0, 2, 0x11, 0x53);
    check("End", SDL_SCANCODE_END, 0, 2, 0x11, 0x44);
    check("Left", SDL_SCANCODE_LEFT, 0, 1, 0x13, 0);
    check("Ctrl+Left (FPGA: no Ctrl code)", SDL_SCANCODE_LEFT, KMOD_LCTRL, 1, 0x13, 0);
    check("Ctrl+Home", SDL_SCANCODE_HOME, KMOD_LCTRL, 2, 0x11, 0x52);
    check("Ctrl+Delete", SDL_SCANCODE_DELETE, KMOD_LCTRL, 1, 0x19, 0);
    check("F2", SDL_SCANCODE_F2, 0, 2, 0x0B, 0x41);
    check("F7 (remapped)", SDL_SCANCODE_F7, 0, 2, 0x0B, 0x43);
    check("F11 (remapped)", SDL_SCANCODE_F11, 0, 2, 0x0B, 0x78);
    check("Shift+Tab", SDL_SCANCODE_TAB, KMOD_LSHIFT, 2, 0x0B, 0x09);
    check("a", SDL_SCANCODE_A, 0, 1, 'a', 0);
    check("Shift+a", SDL_SCANCODE_A, KMOD_LSHIFT, 1, 'A', 0);
    check("CapsLock+1", SDL_SCANCODE_1, KMOD_CAPS, 1, '!', 0);
    check("z key (German y)", SDL_SCANCODE_Z, 0, 1, 'y', 0);
    check("Ctrl+h", SDL_SCANCODE_H, KMOD_LCTRL, 1, 0x08, 0);
    check("Ctrl+1", SDL_SCANCODE_1, KMOD_LCTRL, 0, 0, 0);
    check("ae", SDL_SCANCODE_APOSTROPHE, 0, 1, 0x7B, 0);
    check("ss", SDL_SCANCODE_MINUS, 0, 1, 0x7E, 0);
    check("AltGr+q", SDL_SCANCODE_Q, KMOD_RALT, 1, '@', 0);
    check("AltGr+ss: backslash", SDL_SCANCODE_MINUS, KMOD_RALT, 1, 0x5C, 0);
    check("AltGr+q (X11 mode switch)", SDL_SCANCODE_Q, KMOD_MODE, 1, '@', 0);
    check("Ctrl+AltGr+q (Windows AltGr)", SDL_SCANCODE_Q, KMOD_LCTRL | KMOD_RALT, 1, '@', 0);
    check("Shift+^ ('@' of the FPGA table)", SDL_SCANCODE_GRAVE, KMOD_LSHIFT, 1, '@', 0);
    check("Ctrl+AltGr+0 (Windows AltGr)", SDL_SCANCODE_0, KMOD_LCTRL | KMOD_RALT, 1, 0x7D, 0);
    check("KP 7 NumLock", SDL_SCANCODE_KP_7, KMOD_NUM, 1, '7', 0);
    check("KP 7 no NumLock", SDL_SCANCODE_KP_7, 0, 2, 0x11, 0x53);
    check("KP /", SDL_SCANCODE_KP_DIVIDE, 0, 1, '/', 0);
    check("KP Enter", SDL_SCANCODE_KP_ENTER, 0, 1, 0x0D, 0);
    check("Return", SDL_SCANCODE_RETURN, 0, 1, 0x0D, 0);
    check("Esc", SDL_SCANCODE_ESCAPE, 0, 1, 0x1B, 0);
    check("Ctrl+Esc", SDL_SCANCODE_ESCAPE, KMOD_LCTRL, -1, 0, 0);
    check("Ctrl+Alt+Del", SDL_SCANCODE_DELETE, KMOD_LCTRL | KMOD_LALT, -1, 0, 0);
    printf("key_test: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
