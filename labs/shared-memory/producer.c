#include "channel.h"

int main(int argc, char **argv)
{
    static const int counts[CHANNELS] = {0, CAPACITY, 0, 1, 0};
    sem_t *handles[CHANNELS];
    char names[CHANNELS][32];
    int key = parse_key(argc, argv);
    int id, channel, item;
    volatile struct ring *ring;
    struct ring empty_ring = {0};

#ifdef HITOS_GUEST
    id = shmget(key, sizeof(*ring), 0);
#else
    id = shmget(key, sizeof(*ring), IPC_CREAT | IPC_EXCL | 0600);
#endif
    if (id < 0)
        fail("producer shmget");
    ring = shmat(id, 0, 0);
    if (ring == (void *) -1)
        fail("producer shmat");
    *ring = empty_ring;
    for (channel = 0; channel < CHANNELS; ++channel)
        handles[channel] = open_channel(names[channel], key, channel, counts[channel]);
    printf("PRODUCER pid=%d key=%d id=%d\n", getpid(), key, id);
    fflush(stdout);
    up(handles[READY]);
    for (item = 0; item <= LAST_ITEM; ++item) {
        down(handles[EMPTY]);
        down(handles[MUTEX]);
        if (ring->count < 0 || ring->count >= CAPACITY) {
            fputs("bad producer count\n", stderr);
            return 1;
        }
        ring->data[ring->tail] = item;
        ring->tail = (ring->tail + 1) % CAPACITY;
        if (++ring->count > ring->peak)
            ring->peak = ring->count;
        up(handles[MUTEX]);
        up(handles[FULL]);
    }
    down(handles[DONE]);
    if (ring->count)
        return 1;
    printf("PRODUCER_END peak=%d count=%d\n", ring->peak, ring->count);
    for (channel = 0; channel < CHANNELS; ++channel) {
        if (sem_unlink(names[channel]) < 0)
            fail("sem_unlink");
#ifndef HITOS_GUEST
        if (sem_close(handles[channel]) < 0)
            fail("sem_close");
#endif
    }
#ifndef HITOS_GUEST
    if (shmctl(id, IPC_RMID, 0) < 0 || shmdt((const void *) ring) < 0)
        fail("remove producer segment");
#endif
    return 0;
}
