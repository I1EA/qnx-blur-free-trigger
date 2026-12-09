#include <stdio.h>

/*
 * Host and QEMU sanity check. Build with the same driver as blurtrigger:
 *   qcc -Vgcc_ntox86_64 -o hello examples/hello.c
 * On a machine without the SDP, gcc examples/hello.c -o hello is enough
 * to prove the compiler, not the QNX image.
 */
int main(void)
{
    printf("hello from blurtrigger sanity check\n");
    return 0;
}
