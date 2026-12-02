/* Unit test for the keyboard decoder (key.c) against PS2_Decoder.vhd of the Tang Nano SoC */
#include <stdio.h>
#include "key.h"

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

int main(void)
{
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
