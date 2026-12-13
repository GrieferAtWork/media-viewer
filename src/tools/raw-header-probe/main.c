/* raw-header-probe: run the LibRaw header probe over a file (or a raw byte
   string) and print whether identify() recognised a raw format.
   Usage: raw-header-probe.exe <file> [<file>...]
          raw-header-probe.exe --hex "<hex bytes>" [<hex bytes>...] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../external/libraw/raw_probe.h"

static int probe_file(const char* path)
{
    FILE* f = fopen(path, "rb");
    if (!f) { printf("%s: cannot open\n", path); return 1; }

    unsigned char head[4096];
    size_t n = fread(head, 1, sizeof head, f);
    fclose(f);

    printf("%s: %s (%zu bytes read)\n", path,
           is_raw_image_header(head, n) ? "raw" : "not raw", n);
    return 0;
}

static int probe_hex(const char* hex)
{
    unsigned char head[256];
    size_t n = 0;
    for (const char* p = hex; *p && n < sizeof head; ) {
        while (*p == ' ') ++p;
        if (!*p) break;
        int hi = (*p >= 'a' ? *p - 'a' + 10 : (*p >= 'A' ? *p - 'A' + 10 : *p - '0'));
        int lo = 0;
        if (p[1] && p[1] != ' ') {
            char c = p[1];
            lo = (c >= 'a' ? c - 'a' + 10 : (c >= 'A' ? c - 'A' + 10 : c - '0'));
            p += 2;
        } else {
            ++p;
        }
        head[n++] = (unsigned char)(hi * 16 + lo);
    }
    printf("hex[%zu]: %s\n", n, is_raw_image_header(head, n) ? "raw" : "not raw");
    return 0;
}

int main(int argc, char** argv)
{
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--hex") == 0 && i + 1 < argc) {
            probe_hex(argv[++i]);
        } else {
            probe_file(argv[i]);
        }
    }
    return 0;
}
