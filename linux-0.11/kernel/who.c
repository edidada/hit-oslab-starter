/* HIT system-call lab: one name shared by all processes, up to 23 bytes. */
#include <errno.h>
#include <asm/segment.h>
#include <linux/kernel.h>

#define NAME_LIMIT 23
static char saved_name[NAME_LIMIT + 1];
static unsigned int saved_length;

int sys_iam(const char *name)
{
    char candidate[NAME_LIMIT + 1];
    unsigned int length, i;

    /* Stage the input first: invalid input must leave the old name intact. */
    for (length = 0; length <= NAME_LIMIT; ++length) {
        candidate[length] = get_fs_byte(name + length);
        if (!candidate[length])
            break;
    }
    if (length > NAME_LIMIT)
        return -EINVAL;
    for (i = 0; i <= length; ++i)
        saved_name[i] = candidate[i];
    saved_length = length;
    return length;
}

int sys_whoami(char *name, unsigned int size)
{
    unsigned int i;

    /* The size includes the terminating zero, but the return value does not. */
    if (size <= saved_length)
        return -EINVAL;
    verify_area(name, saved_length + 1);
    for (i = 0; i <= saved_length; ++i)
        put_fs_byte(saved_name[i], name + i);
    return saved_length;
}
