/* One producer, four consumers and a ten-item ring in an inherited file. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#ifdef HITOS_GUEST
#include "hitos_sem.h"
#define open_sem sem_open
#else
#include <semaphore.h>
#include <unistd.h>
static sem_t *open_sem(const char *name, unsigned int value)
{
    return sem_open(name, O_CREAT | O_EXCL, 0600, value);
}
#endif

#define CAPACITY 10
#define LAST_ITEM 500
#define CONSUMERS 4
#define STOP_ITEM (-1)

struct ring {
    int head, tail, count, peak;
    int items[CAPACITY];
};

static int buffer;
static sem_t *empty, *full, *mutex;
static char sem_names[3][32];
static int opened;

static void fail(const char *operation)
{
    perror(operation);
    _exit(1);
}

static void transfer_ring(struct ring *ring, int writing)
{
    char *position = (char *) ring;
    int remaining = sizeof(*ring);
    if (lseek(buffer, 0, SEEK_SET) < 0)
        fail("seek buffer");
    while (remaining > 0) {
        int n = writing ? write(buffer, position, remaining) : read(buffer, position, remaining);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            if (!n)
                errno = EIO;
            fail("transfer buffer");
        }
        position += n;
        remaining -= n;
    }
}

static void wait_for(sem_t *sem)
{
#ifndef PC_UNSYNC
    while (sem_wait(sem) < 0)
        if (errno != EINTR)
            fail("sem_wait");
#endif
}

static void signal_one(sem_t *sem)
{
#ifndef PC_UNSYNC
    if (sem_post(sem) < 0)
        fail("sem_post");
#endif
}

static void put_item(int item)
{
    struct ring ring;
    wait_for(empty);
    wait_for(mutex);
    transfer_ring(&ring, 0);
    if (ring.count >= CAPACITY) {
        fputs("BUFFER_OVERFLOW\n", stderr);
        _exit(1);
    }
    ring.items[ring.tail] = item;
    ring.tail = (ring.tail + 1) % CAPACITY;
    if (++ring.count > ring.peak)
        ring.peak = ring.count;
    transfer_ring(&ring, 1);
    signal_one(mutex);
    signal_one(full);
}

static void consume(void)
{
    struct ring ring;
    int item;
    do {
        wait_for(full);
        wait_for(mutex);
        transfer_ring(&ring, 0);
        if (ring.count <= 0) {
            fputs("BUFFER_UNDERFLOW\n", stderr);
            _exit(1);
        }
        item = ring.items[ring.head];
        ring.head = (ring.head + 1) % CAPACITY;
        --ring.count;
        transfer_ring(&ring, 1);
        if (item != STOP_ITEM) {
            printf("%d: %d\n", getpid(), item);
            if (fflush(stdout) != 0)
                fail("flush consumer output");
        }
        signal_one(mutex);
        signal_one(empty);
    } while (item != STOP_ITEM);
}

static void remove_sems(void)
{
    int i;
    for (i = 0; i < opened; ++i)
        sem_unlink(sem_names[i]);
    opened = 0;
}

int main(void)
{
    struct ring ring = {0};
    char filename[32];
    int pid, i, status, active = 0, failed = 0;
    int children[CONSUMERS + 1] = {0};
    sem_t **handles[3] = {&empty, &full, &mutex};
    unsigned int initial[3] = {CAPACITY, 0, 1};

    sprintf(filename, "pc-%d.buf", getpid());
    buffer = open(filename, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (buffer < 0)
        fail("create buffer");
    /* The open file description survives unlink and is inherited by fork. */
    if (unlink(filename) < 0)
        fail("unlink buffer name");
    transfer_ring(&ring, 1);
#ifndef PC_UNSYNC
    for (i = 0; i < 3; ++i) {
        sprintf(sem_names[i], "/hitos-pc-%d-%d", getpid(), i);
        *handles[i] = open_sem(sem_names[i], initial[i]);
        if (*handles[i] == SEM_FAILED) {
            remove_sems();
            fail("sem_open");
        }
        ++opened;
    }
#endif
    for (i = 0; i <= CONSUMERS; ++i) {
        pid = fork();
        if (pid < 0) {
            perror("fork");
            failed = 1;
            break;
        }
        if (pid == 0) {
            if (i < CONSUMERS)
                consume();
            else {
                int item;
                for (item = 0; item <= LAST_ITEM; ++item)
                    put_item(item);
                for (item = 0; item < CONSUMERS; ++item)
                    put_item(STOP_ITEM);
            }
            _exit(0);
        }
        children[i] = pid;
        ++active;
        printf("%s %d\n", i < CONSUMERS ? "CONSUMER" : "PRODUCER", pid);
        fflush(stdout);
    }
    while (active) {
        if (failed) {
            remove_sems();
            for (i = 0; i <= CONSUMERS; ++i)
                if (children[i])
                    kill(children[i], SIGKILL);
        }
        pid = wait(&status);
        if (pid < 0 && errno == EINTR)
            continue;
        if (pid < 0) {
            perror("wait");
            failed = 1;
            break;
        }
        for (i = 0; i <= CONSUMERS; ++i)
            if (children[i] == pid)
                children[i] = 0;
        --active;
        if (status != 0)
            failed = 1;
    }
    if (!failed) {
        transfer_ring(&ring, 0);
        printf("RING peak=%d count=%d\n", ring.peak, ring.count);
        failed = ring.count != 0;
    }
#if !defined(HITOS_GUEST) && !defined(PC_UNSYNC)
    if (!failed)
        for (i = 0; i < opened; ++i)
            sem_close(*handles[i]);
#endif
    remove_sems();
    close(buffer);
    printf("PC_STATUS %d\n", failed);
    return failed;
}
