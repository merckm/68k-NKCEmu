/*
 * Unit test for saveConfig(): config.yaml is only written if an entry has changed, then only
 * the changed values are replaced (comments, order and formatting are kept), new entries are appended.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"

extern config g_config;

/* front panel functions used by config.c */
void sound_reset(void) {}
void ioe_reset(void) {}
void cas_setFile(const char *f) { (void)f; }
void promer_setFile(const char *f) { (void)f; }
void cent_setFile(const char *f) { (void)f; }
void flo2_open_drive(int d, const char *f) { (void)d; (void)f; }

static int failures = 0;
static const char *FILE_NAME = "config_save_test.yaml";

static void write_text(const char *text)
{
    FILE *f = fopen(FILE_NAME, "wb");
    fputs(text, f);
    fclose(f);
}

static void check_text(const char *expected, int line)
{
    static char buf[4096];
    FILE *f = fopen(FILE_NAME, "rb");
    size_t n = f ? fread(buf, 1, sizeof(buf) - 1, f) : 0;
    if (f)
        fclose(f);
    buf[n] = '\0';
    if (strcmp(buf, expected) != 0)
    {
        printf("line %d: file content\n---\n%s---\nexpected\n---\n%s---\n", line, buf, expected);
        failures++;
    }
}

static const char *ORIGINAL =
    "# NKC configuration\n"
    "- CPUType: 68000            # 68008 or 68000\n"
    "- RamSize: 1856   # RAM in KB\n"
    "- DriveA: ./resources/disks/a.img   # disk A\n"
    "- DriveB:\n";

int main(void)
{
    /* unchanged: the file is not written */
    write_text(ORIGINAL);
    readConfig(FILE_NAME);
    write_text("marker\n");
    saveConfig(FILE_NAME);
    check_text("marker\n", __LINE__);

    /* changed values: only these lines, comment column kept; new entry appended */
    write_text(ORIGINAL);
    readConfig(FILE_NAME);
    g_config.diskA = "./b.img";
    g_config.diskB = "./with: colon.img";
    g_config.casFile = "./x.cas";
    saveConfig(FILE_NAME);
    check_text("# NKC configuration\n"
               "- CPUType: 68000            # 68008 or 68000\n"
               "- RamSize: 1856   # RAM in KB\n"
               "- DriveA: ./b.img                   # disk A\n"
               "- DriveB: './with: colon.img'\n"
               "- CasFile: ./x.cas\n", __LINE__);

    /* the saved file reads back with the same values, a second save writes nothing */
    readConfig(FILE_NAME);
    if (strcmp(g_config.diskB, "./with: colon.img") != 0 || strcmp(g_config.casFile, "./x.cas") != 0)
    {
        printf("read back: DriveB '%s', CasFile '%s'\n", g_config.diskB, g_config.casFile);
        failures++;
    }
    write_text("marker\n");
    saveConfig(FILE_NAME);
    check_text("marker\n", __LINE__);

    remove(FILE_NAME);
    printf("config_save_test: %s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
