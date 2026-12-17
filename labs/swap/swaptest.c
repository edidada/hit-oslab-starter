/* Linux 0.11 guest test for swap partition and Clock page replacement. */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#define __LIBRARY__
#include <unistd.h>

_syscall1(int, swapctl, int, mask)

#define PAGE_WORDS 1024
#define N_PAGES 820
#define FAIL_PAGES 96

static unsigned long arena[N_PAGES * PAGE_WORDS];
static unsigned long fail_arena[FAIL_PAGES * PAGE_WORDS];

static unsigned long page_val(int p, int k, int gen)
{
    return 0xA5000000UL ^ ((unsigned long)(p + 1) * 2654435761UL)
        ^ ((unsigned long)(k + 3) * 1315423911UL) ^ ((unsigned long)gen * 0x13579BDFUL);
}

static unsigned long fail_val(int p, int k)
{
    return 0xF00D0000UL ^ ((unsigned long)(p + 1) * 2246822519UL)
        ^ ((unsigned long)(k + 1) * 3266489917UL);
}

static int verify_original(void)
{
    int p, k;
    unsigned long *pg, expected, actual;

    for (p = 0; p < N_PAGES; p++) {
        int gen = (p < 64) ? 2 : 1;
        pg = &arena[p * PAGE_WORDS];
        for (k = 0; k < PAGE_WORDS; k += 64) {
            expected = page_val(p, k, gen);
            actual = pg[k];
            if (actual != expected) {
                printf("SWAP_FAILED verify p=%d k=%d got=%08lx exp=%08lx\n",
                    p, k, actual, expected);
                return 0;
            }
        }
        expected = page_val(p, PAGE_WORDS - 1, gen);
        actual = pg[PAGE_WORDS - 1];
        if (actual != expected) {
            printf("SWAP_FAILED verify_tail p=%d got=%08lx exp=%08lx\n",
                p, actual, expected);
            return 0;
        }
    }
    return 1;
}

static void dump_swapinfo(const char *tag)
{
    char buf[1024];
    int fd, n;

    fd = open("/proc/swapinfo", O_RDONLY);
    if (fd < 0) {
        printf("SWAP_FAILED open /proc/swapinfo (%s)\n", tag);
        return;
    }
    n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n < 0)
        n = 0;
    buf[n] = '\0';
    printf("SWAPINFO_BEGIN %s\n%sSWAPINFO_END %s\n", tag, buf, tag);
}

int main(void)
{
    int p, k, pid, status;
    unsigned long *pg, expected, actual;

    dump_swapinfo("before");

    /* Phase 1: Fill 820 pages (~3.28 MB > ~3 MB physical user RAM in 4 MB Bochs). */
    for (p = 0; p < N_PAGES; p++) {
        pg = &arena[p * PAGE_WORDS];
        for (k = 0; k < PAGE_WORDS; k += 64)
            pg[k] = page_val(p, k, 1);
        pg[PAGE_WORDS - 1] = page_val(p, PAGE_WORDS - 1, 1);
    }
    dump_swapinfo("after_fill");

    /* Phase 2: Re-touch hot working set (pages 0..63) with generation 2. */
    for (p = 0; p < 64; p++) {
        pg = &arena[p * PAGE_WORDS];
        for (k = 0; k < PAGE_WORDS; k += 64) {
            expected = page_val(p, k, 1);
            actual = pg[k];
            if (actual != expected) {
                printf("SWAP_FAILED phase2 p=%d k=%d got=%08lx exp=%08lx\n",
                    p, k, actual, expected);
                return 1;
            }
            pg[k] = page_val(p, k, 2);
        }
        pg[PAGE_WORDS - 1] = page_val(p, PAGE_WORDS - 1, 2);
    }

    /* Phase 3: Fork with swapped-out pages in parent page tables (tests swap_dup + COW). */
    pid = fork();
    if (pid < 0) {
        printf("SWAP_FAILED fork\n");
        return 1;
    }
    if (pid == 0) {
        /* Read cold page 200 (likely swapped out) and verify, then COW-write it. */
        pg = &arena[200 * PAGE_WORDS];
        expected = page_val(200, 0, 1);
        if (pg[0] != expected || pg[PAGE_WORDS - 1] != page_val(200, PAGE_WORDS - 1, 1)) {
            printf("SWAP_FAILED child_read got=%08lx exp=%08lx\n", pg[0], expected);
            _exit(2);
        }
        pg[0] = 0xCAFEBABEUL;
        if (pg[0] != 0xCAFEBABEUL)
            _exit(3);
        _exit(0);
    }
    if (waitpid(pid, &status, 0) != pid || status != 0) {
        printf("SWAP_FAILED child_status=%d\n", status);
        return 1;
    }
    /* Parent page 200 must still hold original generation 1 value. */
    if (arena[200 * PAGE_WORDS] != page_val(200, 0, 1)) {
        printf("SWAP_FAILED cow_isolation got=%08lx\n", arena[200 * PAGE_WORDS]);
        return 1;
    }
    puts("SWAP_FORK_COW_OK");

    /* Phase 4: Full bit-exact verification across all 820 pages (forces swap-ins). */
    for (p = 0; p < N_PAGES; p++) {
        int gen = (p < 64) ? 2 : 1;
        pg = &arena[p * PAGE_WORDS];
        for (k = 0; k < PAGE_WORDS; k += 64) {
            expected = page_val(p, k, gen);
            actual = pg[k];
            if (actual != expected) {
                printf("SWAP_FAILED verify p=%d k=%d got=%08lx exp=%08lx\n",
                    p, k, actual, expected);
                return 1;
            }
        }
        expected = page_val(p, PAGE_WORDS - 1, gen);
        actual = pg[PAGE_WORDS - 1];
        if (actual != expected) {
            printf("SWAP_FAILED verify_tail p=%d got=%08lx exp=%08lx\n",
                p, actual, expected);
            return 1;
        }
    }
    dump_swapinfo("after_verify");
    printf("SWAP_INTEGRITY_OK pages=%d\n", N_PAGES);

    /* Phase 5: inject one failed swap write; the victim page must stay intact. */
    dump_swapinfo("before_write_fail");
    if (swapctl(1) != 0) {
        printf("SWAP_FAILED swapctl write\n");
        return 1;
    }
    for (p = 0; p < FAIL_PAGES; p++) {
        pg = &fail_arena[p * PAGE_WORDS];
        for (k = 0; k < PAGE_WORDS; k += 64)
            pg[k] = fail_val(p, k);
        pg[PAGE_WORDS - 1] = fail_val(p, PAGE_WORDS - 1);
    }
    dump_swapinfo("after_write_fail");
    for (p = 0; p < FAIL_PAGES; p++) {
        pg = &fail_arena[p * PAGE_WORDS];
        for (k = 0; k < PAGE_WORDS; k += 64) {
            expected = fail_val(p, k);
            if (pg[k] != expected) {
                printf("SWAP_FAILED fail_arena p=%d k=%d got=%08lx exp=%08lx\n",
                    p, k, pg[k], expected);
                return 1;
            }
        }
        expected = fail_val(p, PAGE_WORDS - 1);
        if (pg[PAGE_WORDS - 1] != expected) {
            printf("SWAP_FAILED fail_arena_tail p=%d got=%08lx exp=%08lx\n",
                p, pg[PAGE_WORDS - 1], expected);
            return 1;
        }
    }
    if (!verify_original())
        return 1;
    puts("SWAP_WRITE_FAIL_OK");

    /* Phase 6: inject one failed swap read; the fault must retry and stay intact. */
    dump_swapinfo("before_read_fail");
    if (swapctl(2) != 0) {
        printf("SWAP_FAILED swapctl read\n");
        return 1;
    }
    if (!verify_original())
        return 1;
    dump_swapinfo("after_read_fail");
    puts("SWAP_READ_FAIL_OK");
    return 0;
}
