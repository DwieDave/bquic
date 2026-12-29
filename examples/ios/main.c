// Hands the PEM files named on the command line to the library: certificate, key, root, another root.
#include <stdio.h>
#include "ios.h"

int main(int n, char **files) {
    static uint8_t pem[4][8192];
    size_t len[4];
    if (n != 5) return 2;
    for (int i = 0; i < 4; i++) {
        FILE *f = fopen(files[i + 1], "rb");
        if (!f) return 2;
        len[i] = fread(pem[i], 1, sizeof pem[i], f);
        fclose(f);
    }
    int out = bquic_on_ios(pem[0], len[0], pem[1], len[1], pem[2], len[2], pem[3], len[3]);
    if (blood_last_trap_code()) { fprintf(stderr, "trap: %s\n", blood_last_trap_msg()); return 3; }
    return out;
}
