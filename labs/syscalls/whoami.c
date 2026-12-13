#include <stdio.h>
#define __LIBRARY__
#include <unistd.h>
_syscall2(int, whoami, char *, name, unsigned int, size)

int main(void)
{
    char name[24];
    if (whoami(name, sizeof(name)) < 0) {
        perror("whoami");
        return 1;
    }
    puts(name);
    return 0;
}
