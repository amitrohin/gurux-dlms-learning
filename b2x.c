// vi: ts=4:sts=4:sw=4:et:nosi:noai:nu:syn=off

#include <stdlib.h>
#include <stdio.h>

int main() {
    int hdlc_end = 0;
    while (1) {
        int c = fgetc(stdin);
        if (c < 0)
            break;
        if (c == 0x7e) {
            hdlc_end++;
            if (hdlc_end == 2) {
                fputc('\n', stdout);
            } else if (hdlc_end == 3) {
                fputc('\n', stdout);
                hdlc_end = 0;
            }
        } else
            hdlc_end = 0;
        printf(" %02x", c);
    }
    return 0;
}
