#include <sys/wait.h>
#include "channel.h"

#define CHECK(x) do { if (!(x)) { printf("SHM_FAIL line=%d errno=%d\n", __LINE__, errno); return 1; } } while (0)

int main(void)
{
    int id, other, pid, status;
    volatile unsigned long *page, *distinct;

    CHECK(shmget(1001, 4097, 0) == -1 && errno == EINVAL);
    CHECK(shmget(1001, 0, 0) == -1 && errno == EINVAL);
    CHECK(shmat(-1, 0, 0) == (void *) -1 && errno == EINVAL);
    CHECK(shmat(31, 0, 0) == (void *) -1 && errno == EINVAL);
    id = shmget(1001, 4096, 0);
    other = shmget(1002, 4096, 0);
    CHECK(id >= 0 && other >= 0 && id != other);
    CHECK(shmget(1001, 0, 0) == id);
    page = shmat(id, 0, 0);
    distinct = shmat(other, 0, 0);
    CHECK(page != (void *) -1 && distinct != (void *) -1 && page != distinct);
    CHECK(shmat(id, 0, 0) == (void *) page && page[0] == 0 && page[1023] == 0);
    page[0] = 0x12345678UL;
    page[1023] = 0x11223344UL;
    pid = fork();
    CHECK(pid >= 0);
    if (!pid) {
        if (page[0] != 0x12345678UL || distinct[0] != 0)
            _exit(1);
        page[1023] ^= 0xffffffffUL;
        _exit(0);
    }
    CHECK(waitpid(pid, &status, 0) == pid && status == 0);
    CHECK(page[0] == 0x12345678UL && page[1023] == 0xeeddccbbUL && distinct[0] == 0);
    for (pid = 0; pid < 29; ++pid)
        CHECK(shmget(2000 + pid, 1, 0) >= 0);
    CHECK(shmget(3000, 1, 0) == -1 && errno == ENOMEM);
    puts("SHM_API_AND_FORK_PASS");
    return 0;
}
