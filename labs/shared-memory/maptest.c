#include <stdio.h>
#include <unistd.h>

volatile unsigned long i = 0x12345678UL;

int main(void)
{
    printf("MAP_PROBE pid=%d logical=0x%08lx\n", getpid(), (unsigned long) &i);
    fflush(stdout);
    sleep(1);
    __asm__ volatile ("xchgw %%bx,%%bx" : : : "memory");
    while (i)
        ;
    puts("MAP_EXIT value=0");
    return 0;
}
