/* Exercise the first fork return, repeated blocking switches and lazy x87. */
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

#define TURNS 64

static volatile long private_value = 17;

struct selectors {
    unsigned short tr;
    unsigned short ldt;
};

static int checked_fork(void)
{
    int pid;
    unsigned long bx, cx, dx, si, di;

    __asm__ volatile ("pushfl\n\t"
                      "pushl %%ebp\n\t"
                      "movl $0x66778899,%%ebp\n\t"
                      "movl $0x11223344,%%ebx\n\t"
                      "movl $0x22334455,%%ecx\n\t"
                      "movl $0x33445566,%%edx\n\t"
                      "movl $0x44556677,%%esi\n\t"
                      "movl $0x55667788,%%edi\n\t"
                      "movl $2,%%eax\n\t"
                      "int $0x80\n\t"
                      "cmpl $0x66778899,%%ebp\n\t"
                      "je 1f\n\t"
                      "movl $-1,%%eax\n"
                      "1: popl %%ebp\n\t"
                      "popfl"
                      : "=a" (pid), "=b" (bx), "=c" (cx), "=d" (dx), "=S" (si), "=D" (di)
                      :
                      : "memory");
    if (bx != 0x11223344 || cx != 0x22334455 || dx != 0x33445566
            || si != 0x44556677 || di != 0x55667788)
        return -1;
    return pid;
}

static long x87_peek(void)
{
    long value;

    __asm__ volatile ("fistl %0" : "=m" (value));
    return value;
}

static void x87_replace(long value)
{
    __asm__ volatile ("fninit ; fildl %0" : : "m" (value));
}

static void read_selectors(struct selectors *out)
{
    __asm__ volatile ("str %0 ; sldt %1" : "=m" (out->tr), "=m" (out->ldt));
}

static int child_run(int receive, int send)
{
    int turn;
    unsigned char value;
    struct selectors registers;

    if (x87_peek() != 12345 || private_value != 17)
        return 11;
    private_value = 43;
    x87_replace(54321);
    for (turn = 0; turn < TURNS; turn++) {
        if (read(receive, (char *)&value, 1) != 1 || value != turn || x87_peek() != 54321)
            return 12;
        value ^= 0x5a;
        if (write(send, (char *)&value, 1) != 1)
            return 13;
    }
    read_selectors(&registers);
    if (write(send, (char *)&registers, sizeof(registers)) != sizeof(registers))
        return 14;
    return 0;
}

int main(void)
{
    int to_child[2], from_child[2], pid, turn, status;
    unsigned char value;
    struct selectors parent, child;

    if (pipe(to_child) || pipe(from_child))
        return 1;
    x87_replace(12345);
    pid = checked_fork();
    if (pid < 0)
        return 2;
    if (pid == 0) {
        close(to_child[1]);
        close(from_child[0]);
        _exit(child_run(to_child[0], from_child[1]));
    }
    close(to_child[0]);
    close(from_child[1]);
    for (turn = 0; turn < TURNS; turn++) {
        value = turn;
        if (write(to_child[1], (char *)&value, 1) != 1 || read(from_child[0], (char *)&value, 1) != 1
                || value != (turn ^ 0x5a) || x87_peek() != 12345 || private_value != 17) {
            printf("SWITCH_FAILED turn=%d\n", turn);
            return 3;
        }
    }
    read_selectors(&parent);
    if (read(from_child[0], (char *)&child, sizeof(child)) != sizeof(child))
        return 4;
    if (waitpid(pid, &status, 0) != pid || status != 0)
        return 5;
    if (parent.tr != 0x20 || child.tr != 0x20 || parent.ldt < 0x38
            || child.ldt < 0x38 || parent.ldt == child.ldt)
        return 6;
    printf("SWITCH_REGISTERS_END tr=%04x,%04x ldt=%04x,%04x\n",
           (unsigned) parent.tr, (unsigned) child.tr, (unsigned) parent.ldt, (unsigned) child.ldt);
    printf("SWITCH_X87_END parent=%ld child=54321\n", x87_peek());
    printf("SWITCH_PIPES_END turns=%d private=%ld\n", TURNS, private_value);
    puts("SWITCH_END");
    return 0;
}
