#include <stdio.h>
#define __LIBRARY__
#include <unistd.h>
_syscall1(int, iam, const char *, name)

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: iam NAME\n");
        return 1;
    }
    if (iam(argv[1]) < 0) {
        perror("iam");
        return 1;
    }
    return 0;
}
