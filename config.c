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

#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <yaml.h>
#include "config.h"
#include "sound.h"
#include "ioe.h"
#include "cas.h"
#include "promer.h"
#include "centronics.h"
#include "flo2.h"

config g_config;
long g_romAddr = -1;

/* Configuration entries as text (name, value), as written to config.yaml */
#define CFG_MAX_ENTRIES 128
typedef struct
{
    char name[24];
    char value[512];
} cfg_entry;

static cfg_entry g_loaded[CFG_MAX_ENTRIES];   /* entries after reading the configuration */
static int g_loadedCount = -1;                /* -1: configuration not read */

static void addEntry(cfg_entry *e, int *n, const char *name, const char *value)
{
    if (*n >= CFG_MAX_ENTRIES)
        return;
    snprintf(e[*n].name, sizeof(e[*n].name), "%s", name);
    snprintf(e[*n].value, sizeof(e[*n].value), "%s", value != NULL ? value : "");
    (*n)++;
}

int getRomIndex(long addr)
{
    int index = -1;
    switch (addr)
    {
    case 0xA0000:
        index = 0;
        break;
    case 0xA2000:
        index = 1;
        break;
    case 0xA4000:
        index = 2;
        break;
    case 0xA6000:
        index = 3;
        break;
    case 0xA8000:
        index = 4;
        break;
    case 0xAA000:
        index = 5;
        break;
    case 0xAC000:
        index = 6;
        break;
    case 0xAE000:
        index = 7;
        break;
    case 0xB0000:
        index = 8;
        break;
    case 0xB2000:
        index = 9;
        break;
    case 0xB4000:
        index = 10;
        break;
    case 0xB6000:
        index = 11;
        break;
    case 0xB8000:
        index = 12;
        break;
    case 0xBA000:
        index = 12;
        break;
    case 0xBC000:
        index = 14;
        break;
    case 0xBE000:
        index = 15;
        break;
    case 0xC0000:
        index = 16;
        break;
    case 0xC2000:
        index = 17;
        break;
    case 0xC4000:
        index = 18;
        break;
    case 0xC6000:
        index = 19;
        break;
    case 0xC8000:
        index = 20;
        break;
    case 0xCA000:
        index = 21;
        break;
    case 0xCC000:
        index = 22;
        break;
    case 0xCE000:
        index = 23;
        break;
    case 0xD0000:
        index = 24;
        break;
    case 0xD2000:
        index = 25;
        break;
    case 0xD4000:
        index = 26;
        break;
    case 0xD6000:
        index = 27;
        break;
    case 0xD8000:
        index = 28;
        break;
    case 0xDA000:
        index = 29;
        break;
    case 0xDC000:
        index = 30;
        break;
    case 0xDE000:
        index = 31;
        break;
    case 0xE0000:
        index = 32;
        break;
    case 0xE2000:
        index = 33;
        break;
    case 0xE4000:
        index = 34;
        break;
    case 0xE6000:
        index = 35;
        break;
    }
    /* other addresses (e.g. 68000 ROMs above 1 MB): free slots, start != 0 marks a used slot */
    if (index < 0 && addr > 0 && addr < 0x1000000)
    {
        for (int i = MAX_FIXED_ROMS; i < MAX_ROMS; i++)
            if (g_config.roms[i].start == (unsigned long)addr)
                return i;
        for (int i = MAX_FIXED_ROMS; i < MAX_ROMS; i++)
            if (g_config.roms[i].start == 0)
            {
                g_config.roms[i].start = addr;
                return i;
            }
    }
    return index;
}

long getRomAddress(const char *key)
{
    long addr = -1L;
    char hexAddress[7];
    char *endptr;

    const size_t digits = strlen(key) - 8;
    if (digits == 5 || digits == 6)
    {
        strncpy(hexAddress, key + 8, digits);
        hexAddress[digits] = '\0';
        addr = strtol(hexAddress, &endptr, 16);
        if (*endptr != '\0') /* Some error occured converting the string */
            addr = -1L;
    }
    return addr;
}

int getKeyType(const char *key)
{
    if (strcmp(key, "CPUType") == 0)
        return CPU_TYPE;
    if (strcmp(key, "CPUSpeed") == 0)
        return CPU_SPEED_MHZ;
    if (strcmp(key, "NumWaitStates") == 0)
        return NUM_WAIT_STATES;
    if (strcmp(key, "GDP64XMag") == 0)
        return GDP64_X_MAG;
    if (strcmp(key, "GDP64YMag") == 0)
        return GDP64_Y_MAG;
    if (strcmp(key, "Col256XMag") == 0)
        return COL256_X_MAG;
    if (strcmp(key, "Col256YMag") == 0)
        return COL256_Y_MAG;
    if (strcmp(key, "Col256RAM") == 0)
        return COL256_RAM;
    if (strcmp(key, "KeyDILSwitches") == 0)
        return KEY_DIL_SWITCHES;
    if (strcmp(key, "MouseSpeed") == 0)
        return MOUSE_SPEED;
    if (strcmp(key, "MouseCapture") == 0)
        return MOUSE_CAPTURE;
    if (strcmp(key, "RamSize") == 0)
        return RAM_SIZE;
    if (strcmp(key, "SDCard0") == 0)
        return SD_CARD_0;
    if (strcmp(key, "SDCard1") == 0)
        return SD_CARD_1;
    if (strcmp(key, "SoundDriver") == 0)
        return SOUND_DRIVER;
    if (strcmp(key, "CasFile") == 0)
        return CAS_FILE;
    if (strcmp(key, "ListFile") == 0)
        return LST_FILE;
    if (strcmp(key, "PromFile") == 0)
        return PROM_FILE;
    if (strcmp(key, "JoystickA") == 0)
        return JOYSTICK_A;
    if (strcmp(key, "JoystickB") == 0)
        return JOYSTICK_B;
    if (strcmp(key, "BankBootRom") == 0)
        return BANKBOOT_ROM;
    if (strcmp(key, "GPRom68000") == 0)
        return GP_ROM_68000;
    if (strcmp(key, "GPRomAddr68000") == 0)
        return GP_ROM_ADDR_68000;
    if (strncmp(key, "RomPath_", 8) == 0)
    {
        g_romAddr = getRomAddress(key);
        if (g_romAddr == -1L)
            return CONFIG_UNKNOWN;
        return ROM_PATH;
    }
    if (strncmp(key, "RomSize_", 8) == 0)
    {
        g_romAddr = getRomAddress(key);
        if (g_romAddr == -1L)
            return CONFIG_UNKNOWN;
        return ROM_SIZE;
    }
    if (strcmp(key, "DriveA") == 0)
        return DISK_A;
    if (strcmp(key, "DriveB") == 0)
        return DISK_B;
    if (strcmp(key, "DriveC") == 0)
        return DISK_C;
    if (strcmp(key, "DriveD") == 0)
        return DISK_D;

    return CONFIG_UNKNOWN;
}

static void readConfigFile(const char *config_file)
{
    FILE *fh = fopen(config_file, "r");
    yaml_parser_t parser;
    yaml_token_t token; /* new variable */
    int type;
    int romIndex;
    /*  state = 0 = expect key
     *  state = 1 = expect value
     */
    int state = 0;

    g_config.simSpeed = 0;          // Default to run in Turbo mode
    g_config.cpuType = 68008;       // CPU type of the NKC: 68008 or 68000
    g_config.mouseSpeed = 100;      // Mouse sensitivity in percent, 100: 1 count per GDP pixel
    g_config.ramSize = 0;           // RAM size in KB, 0: default of the CPU type
    g_config.gpRomAddr68000 = 0x1D0000; // 68000: GP ROM address, GP RAM follows
    g_config.mouseCapture = 1;      // Capture the mouse in the GDP window (if pointer warping works)
    g_config.cpuSpeed = 8;          // Simulated CPU Speed in MHz
    g_config.setINT = 0;            // Default to not to connect the vertical blank signal with the INT line
    g_config.setNMI = 1;            // Default to connect the INT and NMI lines together to generate a level 7 interrupt
    g_config.numWaitStates = 3;     // Default to 3 wait states

    /* Initialize parser */
    if (!yaml_parser_initialize(&parser))
    {
        log_error("Failed to initialize configuration file parser!");
        return;
    }
    if (fh == NULL)
    {
        log_error("Failed to open config file %s!",config_file);
        return;
    }

    /* Set input file */
    yaml_parser_set_input_file(&parser, fh);

    /* BEGIN new code */
    do
    {
        char *tk;

        yaml_parser_scan(&parser, &token);

        switch (token.type)
        {
        case YAML_KEY_TOKEN:
            state = 0;
            break;
        case YAML_VALUE_TOKEN:
            state = 1;
            break;
        case YAML_SCALAR_TOKEN:
            tk = (char *)token.data.scalar.value;
            if (state == 0)
            {
                type = getKeyType(tk);
            }
            else
            {
                switch (type)
                {
                case CPU_TYPE:
                    g_config.cpuType = strtol(tk, NULL, 0);
                    break;
                case CPU_SPEED_MHZ:
                    g_config.cpuSpeed = strtol(tk, NULL, 0);
                    break;
                case NUM_WAIT_STATES:
                    g_config.numWaitStates = strtol(tk, NULL, 0);
                    break;
                case GDP64_X_MAG:
                    g_config.gdp64XMag = strtol(tk, NULL, 0);
                    break;
                case GDP64_Y_MAG:
                    g_config.gdp64YMag = strtol(tk, NULL, 0);
                    break;
                case COL256_X_MAG:
                    g_config.col256XMag = strtol(tk, NULL, 0);
                    break;
                case COL256_RAM:
                    g_config.col256RAMAddr = strtol(tk, NULL, 0);
                    break;
                case COL256_Y_MAG:
                    g_config.col256YMag = strtol(tk, NULL, 0);
                    break;
                case RAM_SIZE:
                    g_config.ramSize = strtol(tk, NULL, 0);
                    break;
                case MOUSE_CAPTURE:
                    g_config.mouseCapture = strtol(tk, NULL, 0);
                    break;
                case MOUSE_SPEED:
                    g_config.mouseSpeed = strtol(tk, NULL, 0);
                    break;
                case KEY_DIL_SWITCHES:
                    g_config.keyDILSwitches = strtol(tk, NULL, 0);
                    break;
                case SOUND_DRIVER:
                    g_config.soundDriver = strdup(tk);
                    break;
                case CAS_FILE:
                    g_config.casFile = strdup(tk);
                    break;
                case LST_FILE:
                    g_config.listFile = strdup(tk);
                    break;
                case PROM_FILE:
                    g_config.promFile = strdup(tk);
                    break;
                case JOYSTICK_A:
                    g_config.joystickA = strdup(tk);
                    break;
                case JOYSTICK_B:
                    g_config.joystickB = strdup(tk);
                    break;
                case BANKBOOT_ROM:
                    g_config.bankBootRom = strdup(tk);
                    break;
                case GP_ROM_68000:
                    g_config.gpRom68000 = strdup(tk);
                    break;
                case GP_ROM_ADDR_68000:
                    g_config.gpRomAddr68000 = strtoul(tk, NULL, 0);
                    break;
                case ROM_PATH:
                    romIndex = getRomIndex(g_romAddr);
                    if (romIndex >= 0 && romIndex < MAX_ROMS)
                    {
                        g_config.roms[romIndex].path = strdup(tk);
                        g_config.roms[romIndex].start = g_romAddr;
                    }
                    break;
                case ROM_SIZE:
                    romIndex = getRomIndex(g_romAddr);
                    if (romIndex >= 0 && romIndex < MAX_ROMS)
                        g_config.roms[romIndex].size = strtol(tk, NULL, 0);
                    break;
                case DISK_A:
                    g_config.diskA = strdup(tk);
                    break;
                case DISK_B:
                    g_config.diskB = strdup(tk);
                    break;
                case DISK_C:
                    g_config.diskC = strdup(tk);
                    break;
                case SD_CARD_0:
                    g_config.sdCard0 = strdup(tk);
                    break;
                case SD_CARD_1:
                    g_config.sdCard1 = strdup(tk);
                    break;
                case DISK_D:
                    g_config.diskD = strdup(tk);
                    break;
                }
            }
            break;
        default:
            break;	
        }
        if (token.type != YAML_STREAM_END_TOKEN)
            yaml_token_delete(&token);
    } while (token.type != YAML_STREAM_END_TOKEN);
    yaml_token_delete(&token);
    /* END new code */

    /* Cleanup */
    yaml_parser_delete(&parser);
    fclose(fh);
    return;
}

/* All entries of the current configuration */
static int collectConfig(cfg_entry *e)
{
    char token[20];
    char value[20];
    int n = 0;

    // Write Config elements
    sprintf(value,"%u", g_config.cpuType);
    addEntry(e, &n, "CPUType",value);
    sprintf(value,"%u", g_config.cpuSpeed);
    addEntry(e, &n, "CPUSpeed",value);
    sprintf(value,"%u", g_config.numWaitStates);
    addEntry(e, &n, "NumWaitStates",value);
    sprintf(value,"%u", g_config.gdp64XMag);
    addEntry(e, &n, "GDP64XMag",value);
    sprintf(value,"%u", g_config.gdp64YMag);
    addEntry(e, &n, "GDP64YMag",value);
    sprintf(value,"%u", g_config.col256XMag);
    addEntry(e, &n, "Col256XMag",value);
    sprintf(value,"%u", g_config.col256YMag);
    addEntry(e, &n, "Col256YMag",value);
    sprintf(value,"0x%08X", g_config.col256RAMAddr);
    addEntry(e, &n, "Col256RAM",value);
    sprintf(value,"0x%02X", g_config.keyDILSwitches);
    addEntry(e, &n, "KeyDILSwitches",value);
    sprintf(value,"%d", g_config.ramSize);
    addEntry(e, &n, "RamSize",value);
    sprintf(value,"%d", g_config.mouseCapture);
    addEntry(e, &n, "MouseCapture",value);
    sprintf(value,"%d", g_config.mouseSpeed);
    addEntry(e, &n, "MouseSpeed",value);

    addEntry(e, &n, "SoundDriver", g_config.soundDriver);
    addEntry(e, &n, "CasFile", g_config.casFile);
    addEntry(e, &n, "ListFile", g_config.listFile);
    addEntry(e, &n, "PromFile", g_config.promFile);
    addEntry(e, &n, "JoystickA", g_config.joystickA);
    addEntry(e, &n, "JoystickB", g_config.joystickB);
    addEntry(e, &n, "BankBootRom", g_config.bankBootRom);
    addEntry(e, &n, "GPRom68000", g_config.gpRom68000);
    sprintf(value,"0x%06lX", g_config.gpRomAddr68000);
    addEntry(e, &n, "GPRomAddr68000",value);

    int i = 0;
    for (int address = 0xA0000; address < 0xE8000; address += 0x2000) {

        // Write RomPath
        sprintf(token,"RomPath_%05X", address);
        addEntry(e, &n, token, g_config.roms[i].path);
        // Write RomSize
        sprintf(token,"RomSize_%05X", address);
        sprintf(value,"%lu", g_config.roms[i].size);
        addEntry(e, &n, token,value);
        i++;
    }
    for (i = MAX_FIXED_ROMS; i < MAX_ROMS; i++)
    {
        if (g_config.roms[i].start == 0)
            continue;
        sprintf(token,"RomPath_%06lX", g_config.roms[i].start);
        addEntry(e, &n, token, g_config.roms[i].path);
        sprintf(token,"RomSize_%06lX", g_config.roms[i].start);
        sprintf(value,"%lu", g_config.roms[i].size);
        addEntry(e, &n, token,value);
    }

    // Write Floppy Drives
    addEntry(e, &n, "DriveA", g_config.diskA);
    addEntry(e, &n, "DriveB", g_config.diskB);
    addEntry(e, &n, "DriveC", g_config.diskC);
    addEntry(e, &n, "DriveD", g_config.diskD);
    addEntry(e, &n, "SDCard0", g_config.sdCard0);
    addEntry(e, &n, "SDCard1", g_config.sdCard1);
    return n;
}

/* YAML plain scalar or single quoted if needed */
static void yamlValue(const char *v, char *out, size_t size)
{
    const size_t len = strlen(v);
    bool quote = len > 0 && (strchr("'\"&*!|>%@`{}[],#?:- ", v[0]) != NULL || v[len - 1] == ' ' ||
                             strstr(v, ": ") != NULL || strstr(v, " #") != NULL);
    if (!quote)
    {
        snprintf(out, size, "%s", v);
        return;
    }
    size_t o = 0;
    out[o++] = '\'';
    for (size_t i = 0; i < len && o + 3 < size; i++)
    {
        if (v[i] == '\'')
            out[o++] = '\'';
        out[o++] = v[i];
    }
    out[o++] = '\'';
    out[o] = '\0';
}

static const cfg_entry *findEntry(const cfg_entry *e, int n, const char *name)
{
    for (int i = 0; i < n; i++)
        if (strcmp(e[i].name, name) == 0)
            return &e[i];
    return NULL;
}

/*
 Saves the configuration (front panel selections like disk images, cassette file, ...).
 The file is only written if an entry has changed since reading it. Only the changed entries
 are replaced in the existing file, comments, order and formatting are kept; new entries are
 appended.
 */
void saveConfig(const char *config_file)
{
    static cfg_entry cur[CFG_MAX_ENTRIES];
    const int n = collectConfig(cur);
    bool changed[CFG_MAX_ENTRIES] = {false};
    int numChanged = 0;
    for (int i = 0; i < n; i++)
    {
        const cfg_entry *old = g_loadedCount >= 0 ? findEntry(g_loaded, g_loadedCount, cur[i].name) : NULL;
        if (old == NULL || strcmp(old->value, cur[i].value) != 0)
        {
            changed[i] = true;
            numChanged++;
        }
    }
    if (numChanged == 0)
    {
        log_debug("Configuration unchanged, %s not written", config_file);
        return;
    }

    /* read the existing file */
    char *text = NULL;
    long size = 0;
    FILE *fh = fopen(config_file, "rb");
    if (fh != NULL)
    {
        fseek(fh, 0, SEEK_END);
        size = ftell(fh);
        fseek(fh, 0, SEEK_SET);
        text = malloc((size_t)size + 1);
        if (text == NULL || fread(text, 1, (size_t)size, fh) != (size_t)size)
            size = 0;
        fclose(fh);
    }

    char tmpName[1024];
    snprintf(tmpName, sizeof(tmpName), "%s.tmp", config_file);
    FILE *out = fopen(tmpName, "wb");
    if (out == NULL)
    {
        log_error("Could not save new config to file %s", config_file);
        free(text);
        return;
    }
    bool done[CFG_MAX_ENTRIES] = {false};
    bool crlf = false;
    long pos = 0;
    while (pos < size)
    {
        long eol = pos;
        while (eol < size && text[eol] != '\n')
            eol++;
        long lineEnd = eol;                         /* without \r\n */
        if (lineEnd > pos && text[lineEnd - 1] == '\r')
        {
            lineEnd--;
            crlf = true;
        }
        /* "- Key: value   # comment" */
        long p = pos;
        while (p < lineEnd && (text[p] == ' ' || text[p] == '\t'))
            p++;
        int idx = -1;
        long colon = -1;
        if (p + 1 < lineEnd && text[p] == '-' && text[p + 1] == ' ')
        {
            long k = p + 2;
            while (k < lineEnd && text[k] == ' ')
                k++;
            colon = k;
            while (colon < lineEnd && text[colon] != ':')
                colon++;
            if (colon < lineEnd && colon - k < (long)sizeof(cur[0].name))
            {
                char key[sizeof(cur[0].name)];
                memcpy(key, &text[k], (size_t)(colon - k));
                key[colon - k] = '\0';
                for (int i = 0; i < n; i++)
                    if (strcmp(cur[i].name, key) == 0)
                        idx = i;
            }
        }
        if (idx >= 0 && changed[idx] && !done[idx])
        {
            /* value up to the comment (whitespace + '#') or the end of the line */
            long v = colon + 1;
            while (v < lineEnd && text[v] == ' ')
                v++;
            long ve = v;
            long comment = lineEnd;
            while (ve < lineEnd)
            {
                if (text[ve] == '#' && ve > colon + 1 && (text[ve - 1] == ' ' || text[ve - 1] == '\t'))
                {
                    comment = ve;
                    break;
                }
                ve++;
            }
            long valEnd = comment;
            while (valEnd > v && (text[valEnd - 1] == ' ' || text[valEnd - 1] == '\t'))
                valEnd--;
            char val[1100];
            yamlValue(cur[idx].value, val, sizeof(val));
            fwrite(&text[pos], 1, (size_t)(colon + 1 - pos), out);
            if (val[0] != '\0')
                fprintf(out, " %s", val);
            if (comment < lineEnd)
            {
                /* keep the column of the comment if possible */
                const long oldCol = comment - pos;
                const long newCol = (colon + 1 - pos) + (val[0] != '\0' ? 1 + (long)strlen(val) : 0);
                long pad = oldCol - newCol;
                if (pad < 1)
                    pad = 1;
                fprintf(out, "%*s", (int)pad, "");
                fwrite(&text[comment], 1, (size_t)(lineEnd - comment), out);
            }
            fwrite(&text[lineEnd], 1, (size_t)(eol - lineEnd + (eol < size ? 1 : 0)), out);
            done[idx] = true;
        }
        else
            fwrite(&text[pos], 1, (size_t)(eol - pos + (eol < size ? 1 : 0)), out);
        pos = eol + 1;
    }
    if (size > 0 && text[size - 1] != '\n')
        fputs(crlf ? "\r\n" : "\n", out);
    /* entries not in the file: append */
    for (int i = 0; i < n; i++)
    {
        if (!changed[i] || done[i])
            continue;
        char val[1100];
        yamlValue(cur[i].value, val, sizeof(val));
        fprintf(out, "- %s:%s%s%s", cur[i].name, val[0] != '\0' ? " " : "", val, crlf ? "\r\n" : "\n");
    }
    fclose(out);
    free(text);
    remove(config_file);                            /* rename() doesn't replace on Windows */
    if (rename(tmpName, config_file) != 0)
    {
        log_error("Could not save new config to file %s", config_file);
        return;
    }
    log_info("Configuration saved to %s (%d entries changed)", config_file, numChanged);
    memcpy(g_loaded, cur, sizeof(cur[0]) * (size_t)n);
    g_loadedCount = n;
}

void setAudioDevice(const char *device_name)
{
    free(g_config.soundDriver);
    g_config.soundDriver = strdup(device_name);
    sound_reset(g_config.soundDriver);
}

void setJoystickA(const char *device_name)
{
    free(g_config.joystickA);
    g_config.joystickA = strdup(device_name);
    ioe_reset(g_config.joystickA, g_config.joystickB);
}

void setJoystickB(const char *device_name)
{
    free(g_config.joystickB);
    g_config.joystickB = strdup(device_name);
    ioe_reset(g_config.joystickA, g_config.joystickB);
}

void setCasFileName(const char *file_name)
{
    free(g_config.casFile);
    g_config.casFile = strdup(file_name);
    cas_setFile(g_config.casFile);
}

void setPromFileName(const char *file_name)
{
    free(g_config.promFile);
    g_config.promFile = strdup(file_name);
    promer_setFile(g_config.promFile);
}

void setListFileName(const char *file_name)
{
    free(g_config.listFile);
    g_config.listFile = strdup(file_name);
    cent_setFile(g_config.listFile);
}

void setFloppyA(const char *floppy_image)
{
    free(g_config.diskA);
    g_config.diskA = strdup(floppy_image);
    flo2_open_drive(0, g_config.diskA);
}

void setFloppyB(const char *floppy_image)
{
    free(g_config.diskB);
    g_config.diskB = strdup(floppy_image);
    flo2_open_drive(1, g_config.diskB);
}

void setFloppyC(const char *floppy_image)
{
    free(g_config.diskB);
    g_config.diskB = strdup(floppy_image);
    flo2_open_drive(2, g_config.diskB);
}

void setFloppyD(const char *floppy_image)
{
    free(g_config.diskB);
    g_config.diskB = strdup(floppy_image);
    flo2_open_drive(3, g_config.diskB);
}

/* Reads the configuration and remembers its entries (saveConfig() writes only changes) */
void readConfig(const char *config_file)
{
    readConfigFile(config_file);
    g_loadedCount = collectConfig(g_loaded);
}
