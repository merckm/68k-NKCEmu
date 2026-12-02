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

#ifndef HEADER__CONFIG
#define HEADER__CONFIG

#define CPU_SPEED_MHZ 1
#define NUM_WAIT_STATES 2
#define GDP64_X_MAG 3
#define GDP64_Y_MAG 4
#define COL256_X_MAG 5
#define COL256_Y_MAG 6
#define COL256_RAM 7
#define KEY_DIL_SWITCHES 8
#define CPU_TYPE 9

#define SOUND_DRIVER 11
#define CAS_FILE 12
#define LST_FILE 13
#define PROM_FILE 14
#define JOYSTICK_A 15
#define JOYSTICK_B 16
#define BANKBOOT_ROM 17
#define ROM_PATH 18
#define ROM_SIZE 19
#define DISK_A 20
#define DISK_B 21
#define DISK_C 22
#define DISK_D 23
#define GP_ROM_68000 24
#define MOUSE_SPEED 25
#define MOUSE_CAPTURE 26
#define RAM_SIZE 27
#define SD_CARD_0 28
#define SD_CARD_1 29
#define GP_ROM_ADDR_68000 30
#define CONFIG_UNKNOWN 1000
#define MAX_FIXED_ROMS 36   /* RomPath_A0000..RomPath_E6000 (68008 ROM slots) */
#define MAX_ROMS 44         /* + 8 slots with a free address: RomPath_XXXXXX / RomSize_XXXXXX */

typedef struct {
    char * path;
    unsigned long start;
    unsigned long size;
} rom;


typedef struct {
	int simSpeed;
	int cpuType;            /* 68008 (8 bit IO bus) or 68000 (16 bit IO bus) */
	int cpuSpeed;
	int numWaitStates;
	int setINT;
	int setNMI;
	int gdp64XMag;
	int gdp64YMag;
	int col256XMag;
	int col256YMag;
	int col256RAMAddr;
	int keyDILSwitches;
	int ramSize;              /* RAM size in KB from address 0, 0: default (68008 512, 68000 1856) */
	int mouseCapture;         /* 1: capture the mouse when it enters the GDP window */
	int mouseSpeed;           /* mouse sensitivity in percent (100 = default: 1 count per GDP pixel) */
	char * soundDriver;
	char * casFile;
	char * listFile;
	char * promFile;
	char * joystickA;
	char * joystickB;
	char * bankBootRom;
	char * gpRom68000;       /* 68000: GP ROM, loaded to gpRomAddr68000 */
	unsigned long gpRomAddr68000; /* 68000: GP ROM address (default 0x1D0000), GP RAM follows */
	rom roms[MAX_ROMS];
	char * diskA;
	char * diskB;
	char * diskC;
	char * diskD;
	char * sdCard0;          /* SD card images at the SPI interface (raw, multiple of 512 KB) */
	char * sdCard1;
} config;

#ifdef __cplusplus
extern "C"
{
#endif

    void readConfig(const char * config_file);
    void saveConfig(const char * config_file);
    void setAudioDevice(const char * device_name);
    void setJoystickA(const char * device_name);
    void setJoystickB(const char * device_name);
    void setCasFileName(const char * file_name);
    void setPromFileName(const char * file_name);
    void setListFileName(const char * file_name);
    void setFloppyA(const char * floppy_image);
    void setFloppyB(const char * floppy_image);
    void setFloppyC(const char * floppy_image);
    void setFloppyD(const char * floppy_image);

#ifdef __cplusplus
}
#endif

#endif /* HEADER__CONFIG */