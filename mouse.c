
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
 Mouse of the NKC (PS2Mouse.vhd of the Tang Nano SoC), ports 0x88..0x8F:
   0x8B buttons (bit 7 left, 6 right, 5 middle, low active)
   0x8C down, 0x8D up, 0x8E right, 0x8F left: 8 bit movement counters
   write 0x8D: copy the counters to the registers, write 0x8E: clear the counters
 The NKC only sees relative movements, the position of its pointer is maintained by the
 NKC software. To keep it aligned with the host pointer, the movement is taken from the
 absolute host position (like the main branch): positions outside of the GDP window are
 limited to the window border, and when the host pointer comes back at another place, the
 way to there is counted, so the NKC pointer follows the host pointer again.
 Differences to the FPGA (where the movement per poll is always small):
   - a counter delivers at most 255 per poll; writing 0x8E after 0x8D removes only what was
     delivered, the rest follows with the next poll (no loss by an 8 bit overflow).
     Writing 0x8E without a preceding 0x8D clears the counters like the FPGA.
 Capturing: when the pointer enters the GDP window (and the window has the input focus), the
 mouse is captured: the host pointer is invisible and is warped back to the window centre when
 it comes near the border, so the NKC pointer can reach every border. The movement is still
 taken from the absolute host positions (desktop pixels, same scaling as without capturing).
 F12 / Alt+F12 or losing the focus releases the mouse (F12 also shows the host pointer again; while
 the mouse is captured F12 isn't passed to the NKC);
 it is captured again after the pointer has left and re-entered the window. Capturing needs pointer warping, which doesn't work e.g. with WSLg
 (Windows / WSL): this is detected and capturing is switched off. MouseCapture: 0 in the
 configuration disables it as well.
 Not captured: when the host pointer leaves the window over a border, the NKC pointer is pushed
 to the same border (the NKC software limits it there), so both pointers are aligned again.
 The host pointer is hidden over the GDP window by a transparent cursor (SDL_ShowCursor
 doesn't work with WSLg).
 Sensitivity: MouseSpeed (config) in percent, 100 (default) = one count per GDP pixel of the
 host movement (window pixels / magnification). Fractions are accumulated.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include "mouse.h"
#include "gdp64.h"
#include "config.h"

extern config g_config;

#define KEY_OFS_ADDR   3u   // 0x8B
#define DOWN_OFS_ADDR  4u   // 0x8C
#define UP_OFS_ADDR    5u   // 0x8D -> copy cnt to regs
#define RIGHT_OFS_ADDR 6u   // 0x8E -> Clear cnt
#define LEFT_OFS_ADDR  7u   // 0x8F

#define MAX_COUNT 255u

#define WINDOW_TITLE         "GDP64 graphics output for NKC 68k"
#define WINDOW_TITLE_CAPTURE WINDOW_TITLE " - Maus gefangen (F12 gibt frei)"

static unsigned int cnt_up = 0, cnt_down = 0, cnt_right = 0, cnt_left = 0;
static bool delivered = false;      /* 0x8D copied the counters since the last 0x8E */
static mouse_registers regs = {.key_stat = 0xFF, .down_reg = 0, .left_reg = 0, .right_reg = 0, .up_reg = 0};

static bool synced = false;         /* last_x / last_y valid */
static int last_x = 0, last_y = 0;  /* last position in window pixels (limited to the window) */
static int acc_x = 0, acc_y = 0;    /* movement not yet converted to counts (window pixels * speed) */

static bool captured = false;
static bool released = false;       /* released by F12: no capturing until the pointer left the window */
static bool has_focus = false;
static bool warp_pending = false;   /* pointer was warped to the centre, the event may still come */
static int warp_from_x = 0, warp_from_y = 0;    /* position before the warp */
static int warp_misses = 0;         /* events after a warp that still came from the old position */
static bool warp_broken = false;    /* warping has no effect: no capturing */
static SDL_Cursor *blank_cursor = NULL;

#define WARP_MAX_MISSES 20
#define EDGE_PUSH      1024u        /* counts to push the NKC pointer to a border */
#define EDGE_MARGIN    16           /* window pixels: leaving near a second border (corner) */

static int window_w(void) { return GDP_X_RES * get_x_mag(); }
static int window_h(void) { return GDP_Y_RES * get_y_mag(); }

/* transparent cursor to hide the host pointer over the GDP window */
static void hide_pointer(bool hide)
{
    if (blank_cursor == NULL)
    {
        static const Uint8 zero[8] = {0};
        blank_cursor = SDL_CreateCursor(zero, zero, 8, 8, 0, 0);
    }
    if (hide && blank_cursor != NULL)
        SDL_SetCursor(blank_cursor);
    else
        SDL_SetCursor(SDL_GetDefaultCursor());
}

/* not captured: the host pointer left the window, push the NKC pointer to the same border */
static void push_to_border(void)
{
    const int w = window_w(), h = window_h();
    const int dl = last_x, dr = w - 1 - last_x, dt = last_y, db = h - 1 - last_y;
    int dmin = dl;
    if (dr < dmin) dmin = dr;
    if (dt < dmin) dmin = dt;
    if (db < dmin) dmin = db;
    if (dl == dmin || dl <= EDGE_MARGIN) cnt_left += EDGE_PUSH;
    else if (dr == dmin || dr <= EDGE_MARGIN) cnt_right += EDGE_PUSH;
    /* window y grows downwards: bottom border = "up" counts like PS2Mouse.vhd */
    if (dt == dmin || dt <= EDGE_MARGIN) cnt_down += EDGE_PUSH;
    else if (db == dmin || db <= EDGE_MARGIN) cnt_up += EDGE_PUSH;
    acc_x = acc_y = 0;
}

/* Movement in window pixels (y down) -> NKC counters (GDP pixels, y up) */
static void count_movement(int dx_win, int dy_win)
{
    const int xdiv = (get_x_mag() > 0 ? get_x_mag() : 1) * 100;
    const int ydiv = (get_y_mag() > 0 ? get_y_mag() : 1) * 100;
    int speed = g_config.mouseSpeed;
    if (speed < 1)
        speed = 1;
    else if (speed > 1000)
        speed = 1000;
    acc_x += dx_win * speed;
    acc_y += dy_win * speed;
    const int dx = acc_x / xdiv;    /* C division truncates toward zero */
    const int dy = acc_y / ydiv;
    acc_x -= dx * xdiv;
    acc_y -= dy * ydiv;

    if (dx < 0)
        cnt_left += (unsigned int)-dx;
    else
        cnt_right += (unsigned int)dx;
    /* window y grows downwards: moving down counts "up" like PS2Mouse.vhd */
    if (dy > 0)
        cnt_up += (unsigned int)dy;
    else
        cnt_down += (unsigned int)-dy;
}

static int limit(int v, int max)
{
    return v < 0 ? 0 : (v > max ? max : v);
}


static void set_capture(Uint32 windowID, bool on)
{
    if (on == captured)
        return;
    captured = on;
    warp_pending = false;
    if (on)
        hide_pointer(true);
    SDL_Window *window = SDL_GetWindowFromID(windowID);
    if (window != NULL)
        SDL_SetWindowTitle(window, on ? WINDOW_TITLE_CAPTURE : WINDOW_TITLE);
}

/* captured: keep the invisible host pointer away from the border */
static void keep_inside(Uint32 windowID)
{
    const int w = window_w(), h = window_h();
    if (last_x >= w / 4 && last_x < w * 3 / 4 && last_y >= h / 4 && last_y < h * 3 / 4)
        return;
    SDL_Window *window = SDL_GetWindowFromID(windowID);
    if (window == NULL)
        return;
    SDL_WarpMouseInWindow(window, w / 2, h / 2);
    last_x = w / 2;
    last_y = h / 2;
    warp_pending = true;
}

static int dist2(int x1, int y1, int x2, int y2)
{
    return (x1 - x2) * (x1 - x2) + (y1 - y2) * (y1 - y2);
}

bool mouse_event(SDL_Event *event)
{
    static const BYTE key_map[] = {0x80, 0x20, 0x40};
    switch (event->type)
    {
    case SDL_MOUSEMOTION:
    {
        const int x = limit(event->motion.x, window_w() - 1);
        const int y = limit(event->motion.y, window_h() - 1);
        if (!captured && !released && has_focus && !warp_broken && g_config.mouseCapture)
        {
            set_capture(event->motion.windowID, true);
            synced = false;         /* the way into the window isn't counted */
        }
        if (captured && warp_pending)
        {
            /* an event from before the warp is nearer to the old position than to the centre */
            if (dist2(x, y, warp_from_x, warp_from_y) < dist2(x, y, last_x, last_y))
            {
                if (++warp_misses > WARP_MAX_MISSES)
                {
                    /* the pointer never arrives at the centre: warping isn't supported */
                    warp_broken = true;
                    set_capture(event->motion.windowID, false);
                    fprintf(stderr, "Mouse: pointer warping not supported, capturing disabled\n");
                    last_x = x;
                    last_y = y;
                    break;
                }
                count_movement(x - warp_from_x, y - warp_from_y);
                warp_from_x = x;
                warp_from_y = y;
                break;
            }
            warp_pending = false;
            warp_misses = 0;
        }
        if (synced)
            count_movement(x - last_x, y - last_y);
        last_x = x;
        last_y = y;
        synced = true;
        if (captured)
        {
            warp_from_x = last_x;
            warp_from_y = last_y;
            keep_inside(event->motion.windowID);
        }
        break;
    }
    case SDL_MOUSEBUTTONDOWN:
    {
        const BYTE key = event->button.button - 1;
        if (key < sizeof(key_map))
            regs.key_stat &= ~key_map[key];
        break;
    }
    case SDL_MOUSEBUTTONUP:
    {
        const BYTE key = event->button.button - 1;
        if (key < sizeof(key_map))
            regs.key_stat |= key_map[key];
        break;
    }
    case SDL_KEYDOWN:
        /* F12 (also with Alt) releases the captured mouse; the key isn't passed to the NKC then.
           Not captured, F12 is a normal NKC key (Alt+F12 is ignored by key.c). */
        if (event->key.keysym.sym == SDLK_F12 && captured)
        {
            set_capture(event->key.windowID, false);
            released = true;
            hide_pointer(false);    /* show the host pointer again */
            fprintf(stderr, "Mouse: released (F12)\n");
            return true;
        }
        break;
    case SDL_WINDOWEVENT:
        switch (event->window.event)
        {
        case SDL_WINDOWEVENT_FOCUS_GAINED:
            has_focus = true;
            break;
        case SDL_WINDOWEVENT_FOCUS_LOST:
            has_focus = false;
            set_capture(event->window.windowID, false);
            regs.key_stat = 0xFF;   /* no button up events will come */
            break;
        case SDL_WINDOWEVENT_ENTER:
            hide_pointer(true);
            break;
        case SDL_WINDOWEVENT_LEAVE:
            hide_pointer(false);
            if (!captured && synced)
                push_to_border();
            released = false;
            break;
        default:
            break;
        }
        break;
    default:
        break;
    }
    return false;
}

BYTE bus_mouse_in(const BYTE ofs)
{
    switch (ofs)
    {
    case KEY_OFS_ADDR:
        return regs.key_stat;
    case DOWN_OFS_ADDR:
        return regs.down_reg;
    case UP_OFS_ADDR:
        return regs.up_reg;
    case LEFT_OFS_ADDR:
        return regs.left_reg;
    case RIGHT_OFS_ADDR:
        return regs.right_reg;
    default:
        return 0u;
    }
}

static BYTE take(unsigned int cnt)
{
    return (BYTE)(cnt > MAX_COUNT ? MAX_COUNT : cnt);
}

static unsigned int drop(unsigned int cnt, BYTE taken)
{
    return cnt > taken ? cnt - taken : 0u;
}

void bus_mouse_out(const BYTE ofs, const BYTE data)
{
    (void)data;
    switch (ofs)
    {
    case RIGHT_OFS_ADDR:
        if (delivered)
        {
            /* clear: remove what was delivered, keep the rest for the next poll */
            cnt_up    = drop(cnt_up, regs.up_reg);
            cnt_down  = drop(cnt_down, regs.down_reg);
            cnt_right = drop(cnt_right, regs.right_reg);
            cnt_left  = drop(cnt_left, regs.left_reg);
        }
        else
            cnt_up = cnt_down = cnt_right = cnt_left = 0u;
        delivered = false;
        break;
    case UP_OFS_ADDR:
        regs.up_reg    = take(cnt_up);
        regs.down_reg  = take(cnt_down);
        regs.left_reg  = take(cnt_left);
        regs.right_reg = take(cnt_right);
        delivered = true;
        break;
    default:
        // Nothing to do
        break;
    }
}
