/* Builds the emulator core (68k-nkcemu.c) without its main() for unit tests */
#define main nkc_emulator_main
#include "../68k-nkcemu.c"
