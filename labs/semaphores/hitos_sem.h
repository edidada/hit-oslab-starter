#ifndef HITOS_SEM_H
#define HITOS_SEM_H

#define __LIBRARY__
#include <unistd.h>

typedef struct hitos_sem sem_t;
#define SEM_FAILED ((sem_t *) 0)

#define __NR_sem_open_id __NR_sem_open
static _syscall2(long, sem_open_id, const char *, name, unsigned int, value)
static _syscall1(int, sem_wait, sem_t *, handle)
static _syscall1(int, sem_post, sem_t *, handle)
static _syscall1(int, sem_unlink, const char *, name)

static sem_t *sem_open(const char *name, unsigned int value)
{
    long id = sem_open_id(name, value);
    return id < 0 ? SEM_FAILED : (sem_t *) id;
}

#endif
