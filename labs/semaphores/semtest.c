#include <errno.h>
#include <stdio.h>
#include <sys/wait.h>
#include "hitos_sem.h"

#define CHECK(x) do { if (!(x)) { printf("SEM_FAIL line=%d errno=%d\n", __LINE__, errno); return 1; } } while (0)

static int start_waiter(sem_t *gate, int *channel, char token)
{
    int pid = fork();
    if (pid == 0) {
        char ready = 'r';
        int result;
        close(channel[0]);
        if (write(channel[1], &ready, 1) != 1)
            _exit(3);
        result = sem_wait(gate);
        if (result < 0) {
            if (errno != ENOENT)
                _exit(4);
            token = 'X';
        }
        _exit(write(channel[1], &token, 1) == 1 ? 0 : 5);
    }
    return pid;
}

int main(void)
{
    sem_t *first, *second, *created[32];
    int i, status, one, two, channel[2];
    char token, name[32];

    CHECK(sem_open("", 0) == SEM_FAILED && errno == EINVAL);
    CHECK(sem_open((const char *) 0, 0) == SEM_FAILED && errno == EFAULT);
    CHECK(sem_open("01234567890123456789012345678901", 0) == SEM_FAILED && errno == ENAMETOOLONG);
    CHECK(sem_open("sem-limit", 0x80000000UL) == SEM_FAILED && errno == EINVAL);
    CHECK(sem_unlink("sem-absent") == -1 && errno == ENOENT);
    first = sem_open("sem-count", 1);
    CHECK(first != SEM_FAILED);
    CHECK(sem_open("sem-count", 0x80000000UL) == first);
    CHECK(sem_wait(first) == 0);
    CHECK(sem_post(first) == 0);
    CHECK(sem_wait(first) == 0);
    CHECK(sem_unlink("sem-count") == 0);
    second = sem_open("sem-count", 0x7fffffffUL);
    CHECK(second != SEM_FAILED && second != first);
    CHECK(sem_wait(first) == -1 && errno == EINVAL);
    CHECK(sem_post(first) == -1 && errno == EINVAL);
    CHECK(sem_post(second) == -1 && errno == ERANGE);
    CHECK(sem_unlink("sem-count") == 0);

    first = sem_open("sem-gate", 0);
    CHECK(first != SEM_FAILED && pipe(channel) == 0);
    one = start_waiter(first, channel, '1');
    CHECK(one > 0 && read(channel[0], &token, 1) == 1 && token == 'r');
    sleep(1);
    two = start_waiter(first, channel, '2');
    CHECK(two > 0 && read(channel[0], &token, 1) == 1 && token == 'r');
    close(channel[1]);
    sleep(1);
    CHECK(waitpid(one, &status, WNOHANG) == 0 && waitpid(two, &status, WNOHANG) == 0);
    CHECK(sem_post(first) == 0);
    CHECK(read(channel[0], &token, 1) == 1 && token == '1');
    CHECK(waitpid(one, &status, 0) == one && status == 0);
    CHECK(waitpid(two, &status, WNOHANG) == 0);
    CHECK(sem_unlink("sem-gate") == 0);
    CHECK(read(channel[0], &token, 1) == 1 && token == 'X');
    CHECK(waitpid(two, &status, 0) == two && status == 0);
    close(channel[0]);
    puts("SEM_FIFO_AND_UNLINK_PASS");

    for (i = 0; i < 32; ++i) {
        sprintf(name, "sem-slot-%d", i);
        created[i] = sem_open(name, 0);
        CHECK(created[i] != SEM_FAILED);
    }
    CHECK(sem_open("sem-overflow", 0) == SEM_FAILED && errno == ENOSPC);
    for (i = 0; i < 32; ++i) {
        sprintf(name, "sem-slot-%d", i);
        CHECK(sem_unlink(name) == 0);
    }
    second = sem_open("sem-slot-0", 1);
    CHECK(second != SEM_FAILED && second != created[0]);
    CHECK(sem_post(created[0]) == -1 && errno == EINVAL);
    CHECK(sem_wait(second) == 0 && sem_unlink("sem-slot-0") == 0);
    puts("SEM_API_PASS");
    return 0;
}
