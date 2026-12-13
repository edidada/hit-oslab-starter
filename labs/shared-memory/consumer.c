#include "channel.h"

int main(int argc, char **argv)
{
    static const int counts[CHANNELS] = {0, CAPACITY, 0, 1, 0};
    sem_t *handles[CHANNELS];
    char name[32];
    int key = parse_key(argc, argv);
    int id, channel, ordinal, item;
    volatile struct ring *ring;

    handles[READY] = open_channel(name, key, READY, 0);
    down(handles[READY]);
    id = shmget(key, sizeof(*ring), 0);
    if (id < 0)
        fail("consumer shmget");
    ring = shmat(id, 0, 0);
    if (ring == (void *) -1)
        fail("consumer shmat");
    for (channel = EMPTY; channel < CHANNELS; ++channel)
        handles[channel] = open_channel(name, key, channel, counts[channel]);
    printf("CONSUMER pid=%d key=%d id=%d\n", getpid(), key, id);
    for (ordinal = 0; ordinal <= LAST_ITEM; ++ordinal) {
        down(handles[FULL]);
        down(handles[MUTEX]);
        if (ring->count <= 0 || ring->count > CAPACITY) {
            fputs("bad consumer count\n", stderr);
            return 1;
        }
        item = ring->data[ring->head];
        ring->head = (ring->head + 1) % CAPACITY;
        --ring->count;
        up(handles[MUTEX]);
        up(handles[EMPTY]);
        if (ordinal != item) {
            fprintf(stderr, "expected %d, read %d\n", ordinal, item);
            return 1;
        }
        printf("%d: %d\n", getpid(), item);
    }
    puts("CONSUMER_END");
    if (fflush(stdout) != 0)
        fail("write consumer output");
    up(handles[DONE]);
#ifndef HITOS_GUEST
    if (shmdt((const void *) ring) < 0)
        fail("detach consumer segment");
    for (channel = 0; channel < CHANNELS; ++channel)
        if (sem_close(handles[channel]) < 0)
            fail("sem_close");
#endif
    return 0;
}
