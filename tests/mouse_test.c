/*
 * Unit test for the mouse (mouse.c): registers like PS2Mouse.vhd, movement from the absolute
 * host position (limited to the GDP window, re-entering is counted so the NKC pointer follows
 * the host pointer), counters > 255 are delivered over several polls, MouseSpeed scaling.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gdp64.h"
#include "mouse.h"
#include "config.h"

config g_config;

static int failures = 0;

#define CHECK_EQ(actual, expected)                                                        \
    do                                                                                    \
    {                                                                                     \
        long a_ = (long)(actual), e_ = (long)(expected);                                  \
        if (a_ != e_)                                                                     \
        {                                                                                 \
            printf("%s:%d: %s = %ld, expected %ld\n", __FILE__, __LINE__, #actual, a_, e_); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

#define KEY   3
#define DOWN  4
#define UP    5
#define RIGHT 6
#define LEFT  7

static Uint32 winId;

static void motion(int x, int y)
{
    SDL_Event e;
    memset(&e, 0, sizeof(e));
    e.type = SDL_MOUSEMOTION;
    e.motion.windowID = winId;
    e.motion.x = x;
    e.motion.y = y;
    mouse_event(&e);
}

static void window_event(Uint8 ev)
{
    SDL_Event e;
    memset(&e, 0, sizeof(e));
    e.type = SDL_WINDOWEVENT;
    e.window.windowID = winId;
    e.window.event = ev;
    mouse_event(&e);
}

static void button(Uint32 type, Uint8 b)
{
    SDL_Event e;
    memset(&e, 0, sizeof(e));
    e.type = type;
    e.button.windowID = winId;
    e.button.button = b;
    mouse_event(&e);
}

static bool key_f12(Uint16 mod)
{
    SDL_Event e;
    memset(&e, 0, sizeof(e));
    e.type = SDL_KEYDOWN;
    e.key.windowID = winId;
    e.key.keysym.sym = SDLK_F12;
    e.key.keysym.mod = mod;
    return mouse_event(&e);
}

/* copy (0x8D), read and clear (0x8E) the counters like the NKC software */
static void poll(int *up, int *down, int *right, int *left)
{
    bus_mouse_out(UP, 0);
    *up = bus_mouse_in(UP);
    *down = bus_mouse_in(DOWN);
    *right = bus_mouse_in(RIGHT);
    *left = bus_mouse_in(LEFT);
    bus_mouse_out(RIGHT, 0);
}

int main(void)
{
    setenv("SDL_VIDEODRIVER", "dummy", 0);
    if (SDL_Init(SDL_INIT_VIDEO) != 0)
    {
        printf("SDL_Init: %s\n", SDL_GetError());
        return 2;
    }
    g_config.gdp64XMag = 2;          /* window 1024 x 768 */
    g_config.gdp64YMag = 3;
    g_config.mouseSpeed = 100;       /* 1 count per GDP pixel */
    winId = gdp64_init();
    int up, down, right, left;

    /* first event only synchronizes */
    motion(100, 300);
    motion(110, 291);                  /* 5 GDP pixels right, 3 up on the screen */
    poll(&up, &down, &right, &left);
    CHECK_EQ(right, 5);
    CHECK_EQ(left, 0);
    CHECK_EQ(down, 3);                 /* moving up on the screen counts "down" (PS2Mouse.vhd) */
    CHECK_EQ(up, 0);
    CHECK_EQ(bus_mouse_in(RIGHT), 5);  /* clearing keeps the registers like the FPGA */

    /* leaving the window: limited to the border (x = 0) */
    motion(-40, 291);
    poll(&up, &down, &right, &left);
    CHECK_EQ(left, 55);
    CHECK_EQ(right, 0);

    /* coming back at another place: the way is counted, the pointers stay aligned */
    motion(400, 291);
    poll(&up, &down, &right, &left);
    CHECK_EQ(right, 200);

    /* more than 255: delivered over two polls */
    motion(1023, 291);                 /* 623 window pixels = 311.5 GDP pixels */
    poll(&up, &down, &right, &left);
    CHECK_EQ(right, 255);
    poll(&up, &down, &right, &left);
    CHECK_EQ(right, 56);
    poll(&up, &down, &right, &left);
    CHECK_EQ(right, 0);

    /* clear (0x8E) without a preceding copy clears all counters like the FPGA */
    motion(1000, 291);                 /* 11.5 GDP pixels left incl. the half pixel above */
    bus_mouse_out(RIGHT, 0);
    poll(&up, &down, &right, &left);
    CHECK_EQ(left, 0);

    /* MouseSpeed 25: a quarter of the counts, fractions accumulate */
    motion(100, 300);                  /* at 100 %: no fraction left over */
    poll(&up, &down, &right, &left);
    g_config.mouseSpeed = 25;
    motion(118, 300);                  /* 9 GDP pixels -> 2.25 counts */
    motion(120, 300);                  /* 1 GDP pixel  -> 0.25, sum 2.5 */
    motion(132, 300);                  /* 6 GDP pixels -> 1.5, sum 4 */
    poll(&up, &down, &right, &left);
    CHECK_EQ(right, 4);
    g_config.mouseSpeed = 100;

    /* buttons: low active, bit 7 left, bit 6 right, bit 5 middle; a click doesn't change the scaling */
    CHECK_EQ(bus_mouse_in(KEY), 0xFF);
    button(SDL_MOUSEBUTTONDOWN, SDL_BUTTON_LEFT);
    CHECK_EQ(bus_mouse_in(KEY), 0x7F);
    motion(142, 300);                  /* 5 GDP pixels */
    poll(&up, &down, &right, &left);
    CHECK_EQ(right, 5);
    button(SDL_MOUSEBUTTONDOWN, SDL_BUTTON_RIGHT);
    CHECK_EQ(bus_mouse_in(KEY), 0x3F);
    button(SDL_MOUSEBUTTONUP, SDL_BUTTON_LEFT);
    button(SDL_MOUSEBUTTONUP, SDL_BUTTON_RIGHT);
    button(SDL_MOUSEBUTTONDOWN, SDL_BUTTON_MIDDLE);
    CHECK_EQ(bus_mouse_in(KEY), 0xDF);
    button(SDL_MOUSEBUTTONUP, SDL_BUTTON_MIDDLE);
    CHECK_EQ(bus_mouse_in(KEY), 0xFF);

    /* not captured: leaving over the bottom border pushes the NKC pointer down ("up" counts) */
    motion(500, 760);
    poll(&up, &down, &right, &left);
    window_event(SDL_WINDOWEVENT_LEAVE);
    int total = 0;
    for (int i = 0; i < 8; i++)
    {
        poll(&up, &down, &right, &left);
        total += up;
        CHECK_EQ(left + right + down, 0);
    }
    CHECK_EQ(total, 1024);
    window_event(SDL_WINDOWEVENT_ENTER);

    /* leaving near the left top corner pushes in both directions */
    motion(5, 3);
    poll(&up, &down, &right, &left);
    window_event(SDL_WINDOWEVENT_LEAVE);
    poll(&up, &down, &right, &left);
    CHECK_EQ(left, 255);
    CHECK_EQ(down, 255);
    for (int i = 0; i < 4; i++)
        poll(&up, &down, &right, &left);
    window_event(SDL_WINDOWEVENT_ENTER);

    /* F12 (Alt+F12) releases the captured mouse and shows the host pointer again */
    SDL_Cursor *const defaultCursor = SDL_GetDefaultCursor();  /* NULL with the dummy driver */
    g_config.mouseCapture = 1;
    window_event(SDL_WINDOWEVENT_FOCUS_GAINED);
    motion(500, 400);                  /* centre: captured, no warp */
    CHECK_EQ(strstr(SDL_GetWindowTitle(SDL_GetWindowFromID(winId)), "gefangen") != NULL, 1);
    CHECK_EQ(defaultCursor == NULL || SDL_GetCursor() != defaultCursor, 1);
    CHECK_EQ(key_f12(KMOD_NONE), true);     /* F12 alone, not passed to the NKC */
    CHECK_EQ(strstr(SDL_GetWindowTitle(SDL_GetWindowFromID(winId)), "gefangen") == NULL, 1);
    CHECK_EQ(defaultCursor == NULL || SDL_GetCursor() == defaultCursor, 1);
    motion(520, 400);                  /* stays released */
    CHECK_EQ(strstr(SDL_GetWindowTitle(SDL_GetWindowFromID(winId)), "gefangen") == NULL, 1);
    window_event(SDL_WINDOWEVENT_LEAVE);
    window_event(SDL_WINDOWEVENT_ENTER);
    motion(500, 400);                  /* re-entered: captured again, pointer hidden */
    CHECK_EQ(strstr(SDL_GetWindowTitle(SDL_GetWindowFromID(winId)), "gefangen") != NULL, 1);
    CHECK_EQ(defaultCursor == NULL || SDL_GetCursor() != defaultCursor, 1);
    CHECK_EQ(key_f12(KMOD_LALT), true);     /* Alt+F12 */
    CHECK_EQ(key_f12(KMOD_NONE), false);    /* not captured: F12 is a NKC key */
    window_event(SDL_WINDOWEVENT_LEAVE);
    window_event(SDL_WINDOWEVENT_ENTER);
    window_event(SDL_WINDOWEVENT_FOCUS_LOST);
    for (int i = 0; i < 10; i++)
        poll(&up, &down, &right, &left);

    /* capture with focus; warping without effect (like WSLg) is detected and switched off */
    window_event(SDL_WINDOWEVENT_FOCUS_GAINED);
    motion(1000, 700);                 /* captured, near the border -> warp to the centre */
    for (int i = 0; i < 30; i++)
        motion(1000 - (i % 2), 700);   /* events keep coming from the old position */
    for (int i = 0; i < 5; i++)
        poll(&up, &down, &right, &left);
    motion(989, 700);                  /* from 999 (last event of the loop) */
    poll(&up, &down, &right, &left);
    CHECK_EQ(left, 5);                 /* normal operation without capturing */
    window_event(SDL_WINDOWEVENT_LEAVE);
    window_event(SDL_WINDOWEVENT_ENTER);
    motion(1000, 700);                 /* no new capture attempt: no jump */
    for (int i = 0; i < 10; i++)
        poll(&up, &down, &right, &left);
    motion(1010, 700);
    poll(&up, &down, &right, &left);
    CHECK_EQ(right, 5);

    SDL_Quit();
    printf("mouse_test: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
