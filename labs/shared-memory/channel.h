#ifndef HITOS_SHM_CHANNEL_H
#define HITOS_SHM_CHANNEL_H

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#ifdef HITOS_GUEST
#include "hitos_sem.h"
_syscall3(int, shmget, int, key, unsigned int, size, int, flags)
#define __NR_shmat_offset __NR_shmat
static _syscall3(long, shmat_offset, int, id, const void *, address, int, flags)
static void *shmat(int id, const void *address, int flags)
{
    return (void *) shmat_offset(id, address, flags);
}
#else
#include <semaphore.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#endif

#define CAPACITY 10
#define LAST_ITEM 500

struct ring {
    int head, tail, count, peak;
    int data[CAPACITY];
};

enum channel { READY, EMPTY, FULL, MUTEX, DONE, CHANNELS };

static void fail(const char *message)
{
    perror(message);
    exit(1);
}

static sem_t *open_channel(char *name, int key, int channel, int value)
{
    sem_t *handle;
    sprintf(name, "/hitos-shm-%d-%d", key, channel);
#ifdef HITOS_GUEST
    handle = sem_open(name, value);
#else
    handle = sem_open(name, O_CREAT, 0600, value);
#endif
    if (handle == SEM_FAILED)
        fail("sem_open");
    return handle;
}

static void down(sem_t *handle)
{
    while (sem_wait(handle) < 0)
        if (errno != EINTR)
            fail("sem_wait");
    __asm__ volatile ("" : : : "memory");
}

static void up(sem_t *handle)
{
    __asm__ volatile ("" : : : "memory");
    if (sem_post(handle) < 0)
        fail("sem_post");
}

static int parse_key(int argc, char **argv)
{
    char *end;
    long key;
    if (argc != 2) {
        fputs("expected a positive shared key\n", stderr);
        exit(1);
    }
    errno = 0;
    key = strtol(argv[1], &end, 10);
    if (errno || end == argv[1] || *end || key <= 0 || key > 0x7fffffffL) {
        errno = EINVAL;
        fail("shared key");
    }
    return key;
}

#endif
