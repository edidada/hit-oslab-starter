/* Guest fixture driven through real keyboard scan codes. */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static const char payload[] = "Ab-Zx!135";

static int file_preserves_letters(void)
{
    char result[sizeof(payload)];
    int fd, n;

    fd = open("/usr/root/ttydata", O_CREAT | O_TRUNC | O_RDWR, 0600);
    if (fd < 0)
        return 0;
    n = write(fd, payload, sizeof(payload) - 1);
    if (n == sizeof(payload) - 1 && lseek(fd, 0, SEEK_SET) == 0)
        n = read(fd, result, sizeof(result));
    else
        n = -1;
    close(fd);
    unlink("/usr/root/ttydata");
    return n == sizeof(payload) - 1 && !memcmp(result, payload, sizeof(payload) - 1);
}

int main(void)
{
    char text[64], input[16];
    int stage, len;
    int console = open("/dev/tty0", O_RDWR);

    if (console < 0)
        return 1;
    for (stage = 0; stage < 4; ++stage) {
        if (stage) {
            printf("TERM_WAIT %d\n", stage);
            fflush(stdout);
            len = read(console, input, sizeof(input));
            if (len != 1 || input[0] != '\n')
                return 1;
        }
        /* Cursor movement, clear and SGR must still reach the escape parser. */
        len = sprintf(text, "\033[H\033[2J\033[7m%d:%s\033[0m\r\n", stage, payload);
        if (write(console, text, len) != len || !file_preserves_letters())
            return 1;
        printf("TERM_STAGE %d %s FILE_OK\n", stage, payload);
        fflush(stdout);
        len = read(console, input, sizeof(input));
        if (len != 2 || input[0] != 'x' || input[1] != '\n') {
            printf("TERM_KEYBOARD_FAILED stage=%d bytes=%d\n", stage, len);
            return 1;
        }
        printf("TERM_KEYBOARD_OK %d\n", stage);
        fflush(stdout);
        __asm__ volatile ("xchgw %bx,%bx");
    }
    close(console);
    puts("TERM_END");
    return 0;
}
