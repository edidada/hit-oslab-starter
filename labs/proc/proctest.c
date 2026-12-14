/* Linux 0.11 guest checks through the ordinary filesystem syscalls. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define PS "/proc/psinfo"
#define HD "/proc/hdinfo"
#define INODES "/proc/inodeinfo"
#define DATA "/usr/root/proc-test-data"
#define TEXT_SIZE 4096

static char early[TEXT_SIZE], fresh[TEXT_SIZE];
static const char heading[] = "pid\tstate\tfather\tcounter\tstart_time\n";

static int fail(const char *check)
{
    printf("PROC_FAILED %s (errno %d)\n", check, errno);
    return 1;
}

static int contents(int fd, char *text, int size, int chunk)
{
    int total = 0, n;

    while (total + chunk < size) {
        n = read(fd, text + total, chunk);
        if (n < 0)
            return -1;
        if (!n) {
            text[total] = 0;
            return total;
        }
        total += n;
    }
    return -1;
}

static int snapshot(const char *path, char *text)
{
    int fd, length;

    fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    length = contents(fd, text, TEXT_SIZE, 29);
    close(fd);
    return length;
}

static int has_process(const char *text, int target, int parent)
{
    const char *line = strchr(text, '\n');
    int pid, state, father, counter, start;

    while (line && *++line) {
        if (sscanf(line, "%d%d%d%d%d", &pid, &state, &father, &counter, &start) != 5)
            return 0;
        if (pid == target)
            return father == parent && state >= 0 && state <= 4 && counter >= 0 && start >= 0;
        line = strchr(line, '\n');
    }
    return 0;
}

static int node(const char *path, int id)
{
    struct stat entry;

    if (stat(path, &entry) < 0 || (entry.st_mode & 0177777) != 030444
            || entry.st_rdev != id || entry.st_size != 0)
        return 0;
    printf("PROC_NODE %s inode=%u\n", path, (unsigned) entry.st_ino);
    return 1;
}

static int offsets(void)
{
    int fd, copy, length;
    char byte;

    fd = open(PS, O_RDONLY);
    if (fd < 0)
        return 0;
    copy = dup(fd);
    if (copy < 0 || read(fd, &byte, 1) != 1 || byte != 'p'
            || read(copy, &byte, 1) != 1 || byte != 'i')
        return 0;
    close(fd);
    if (lseek(copy, 0, SEEK_SET) != 0)
        return 0;
    length = contents(copy, early, TEXT_SIZE, 7);
    if (length <= 0 || strncmp(early, heading, strlen(heading)) != 0
            || read(copy, &byte, 1) != 0 || lseek(copy, -1, SEEK_END) != length - 1
            || read(copy, &byte, 1) != 1 || byte != '\n' || read(copy, &byte, 1) != 0
            || lseek(copy, -1, SEEK_SET) != -1 || errno != EINVAL
            || lseek(copy, 1, SEEK_END) != length + 1 || read(copy, &byte, 1) != 0
            || write(copy, "x", 1) != -1 || errno != EBADF)
        return 0;
    return close(copy) == 0;
}

static int processes(void)
{
    int handoff[2], child, old, status, n, seen;
    char byte;

    old = open(PS, O_RDONLY);
    if (old < 0 || pipe(handoff) < 0)
        return 0;
    child = fork();
    if (child < 0)
        return 0;
    if (child == 0) {
        close(old);
        close(handoff[1]);
        n = read(handoff[0], &byte, 1);
        _exit(n == 1 && byte == 'x' ? 0 : 1);
    }
    close(handoff[0]);
    seen = contents(old, early, TEXT_SIZE, 23) > 0
        && !has_process(early, child, getpid())
        && snapshot(PS, fresh) > 0
        && has_process(fresh, getpid(), getppid())
        && has_process(fresh, child, getpid());
    close(old);
    n = write(handoff[1], "x", 1);
    close(handoff[1]);
    if (waitpid(child, &status, 0) != child || status != 0 || n != 1 || !seen
            || snapshot(PS, fresh) <= 0 || has_process(fresh, child, getpid()))
        return 0;
    printf("PROC_LIVE_OK parent=%d child=%d\n", getpid(), child);
    return 1;
}

static int counts(const char *path, const char *pattern)
{
    int total, available, used;

    if (snapshot(path, fresh) <= 0 || sscanf(fresh, pattern, &total, &available, &used) != 3
            || total <= 0 || available < 0 || used < 0 || available + used != total)
        return -1;
    return available;
}

static int bitmaps(void)
{
    static const char blocks[] = "total_blocks: %d\nfree_blocks: %d\nused_blocks: %d";
    static const char inodes[] = "total_inodes: %d\nfree_inodes: %d\nused_inodes: %d";
    static char block[1024];
    int fd, index, blocks_before, inodes_before, blocks_during, inodes_during;

    unlink(DATA);
    blocks_before = counts(HD, blocks);
    inodes_before = counts(INODES, inodes);
    fd = open(DATA, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (blocks_before <= 3 || inodes_before <= 1 || fd < 0)
        return 0;
    for (index = 0; index < 3; index++)
        if (write(fd, block, sizeof(block)) != sizeof(block))
            return 0;
    close(fd);
    blocks_during = counts(HD, blocks);
    inodes_during = counts(INODES, inodes);
    if (unlink(DATA) < 0 || blocks_before - blocks_during != 3
            || inodes_before - inodes_during != 1
            || counts(HD, blocks) != blocks_before || counts(INODES, inodes) != inodes_before)
        return 0;
    printf("PROC_BITMAPS_OK blocks=%d,%d,%d inodes=%d,%d,%d\n",
           blocks_before, blocks_during, blocks_before, inodes_before, inodes_during, inodes_before);
    return 1;
}

int main(void)
{
    struct stat directory;

    if (stat("/proc", &directory) < 0 || !S_ISDIR(directory.st_mode)
            || !node(PS, 0) || !node(HD, 1) || !node(INODES, 2)
            || open(PS, O_WRONLY) != -1 || errno != EACCES
            || open(PS, O_RDONLY | O_TRUNC) != -1 || errno != EACCES)
        return fail("startup nodes and permissions");
    puts("PROC_NODES_OK");
    if (!offsets())
        return fail("read, EOF, seek, dup and write rejection");
    puts("PROC_OFFSETS_OK");
    if (!processes())
        return fail("snapshots across fork and reap");
    if (!bitmaps())
        return fail("live Minix data-zone and inode accounting");
    sync();
    puts("PROC_END");
    return 0;
}
