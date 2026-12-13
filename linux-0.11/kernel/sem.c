/* Named counting semaphores for the HITOS Linux 0.11 lab. */
#include <asm/segment.h>
#include <errno.h>
#include <linux/process_trace.h>
#include <linux/sched.h>

#define SEM_SLOTS 32
#define SEM_NAME_SIZE 32
#define SEM_MAX 0x7fffffffUL

struct waiter {
	struct task_struct *task;
	struct waiter *next;
	volatile int result;
};

static struct semaphore {
	unsigned long id;
	unsigned long count;
	char name[SEM_NAME_SIZE];
	struct waiter *first;
	struct waiter *last;
} semaphores[SEM_SLOTS];

static unsigned long next_id = 1;

static unsigned long lock(void)
{
	unsigned long flags;
	__asm__ volatile ("pushfl; popl %0; cli" : "=r" (flags) : : "memory");
	return flags;
}

static void unlock(unsigned long flags)
{
	__asm__ volatile ("pushl %0; popfl" : : "r" (flags) : "memory", "cc");
}

static int read_name(const char *user, char *name)
{
	unsigned long offset = (unsigned long) user;
	unsigned long limit = get_limit(0x17);
	int i;
	if (!offset || offset >= limit)
		return -EFAULT;
	for (i = 0; i < SEM_NAME_SIZE; ++i) {
		if (i >= limit - offset)
			return -EFAULT;
		name[i] = get_fs_byte(user + i);
		if (!name[i])
			return i ? i : -EINVAL;
	}
	return -ENAMETOOLONG;
}

static int same_name(const char *left, const char *right)
{
	while (*left == *right) {
		if (!*left)
			return 1;
		++left;
		++right;
	}
	return 0;
}

static struct semaphore *find_handle(unsigned long id)
{
	int i;
	if (id)
		for (i = 0; i < SEM_SLOTS; ++i)
			if (semaphores[i].id == id)
				return &semaphores[i];
	return NULL;
}

/* Set the result before making the blocked syscall runnable. */
static void finish_wait(struct semaphore *sem, int result)
{
	struct waiter *waiter = sem->first;
	sem->first = waiter->next;
	if (!sem->first)
		sem->last = NULL;
	waiter->result = result;
	traced_state(waiter->task, TASK_RUNNING, 'J');
}

int sys_sem_open(const char *user_name, unsigned int value)
{
	char name[SEM_NAME_SIZE];
	struct semaphore *empty = NULL;
	struct semaphore *sem;
	unsigned long flags;
	int length = read_name(user_name, name);
	int i, result;
	if (length < 0)
		return length;
	flags = lock();
	for (sem = semaphores; sem < semaphores + SEM_SLOTS; ++sem) {
		if (sem->id && same_name(sem->name, name)) {
			result = sem->id;
			goto done;
		}
		if (!sem->id && !empty)
			empty = sem;
	}
	if (value > SEM_MAX)
		result = -EINVAL;
	else if (!empty || next_id > SEM_MAX)
		result = -ENOSPC;
	else {
		for (i = 0; i <= length; ++i)
			empty->name[i] = name[i];
		empty->count = value;
		empty->id = next_id++;
		result = empty->id;
	}
done:
	unlock(flags);
	return result;
}

int sys_sem_wait(unsigned long id)
{
	struct waiter waiter;
	unsigned long flags = lock();
	struct semaphore *sem = find_handle(id);
	int result = 0;
	if (!sem)
		result = -EINVAL;
	else if (sem->count)
		--sem->count;
	else {
		waiter.task = current;
		waiter.next = NULL;
		waiter.result = 1;
		if (sem->last)
			sem->last->next = &waiter;
		else
			sem->first = &waiter;
		sem->last = &waiter;
		do {
			traced_state(current, TASK_UNINTERRUPTIBLE, 'W');
			schedule();
		} while (waiter.result == 1);
		result = waiter.result;
	}
	unlock(flags);
	return result;
}

int sys_sem_post(unsigned long id)
{
	unsigned long flags = lock();
	struct semaphore *sem = find_handle(id);
	int result = 0;
	if (!sem)
		result = -EINVAL;
	else if (sem->first)
		finish_wait(sem, 0);
	else if (sem->count == SEM_MAX)
		result = -ERANGE;
	else
		++sem->count;
	unlock(flags);
	return result;
}

int sys_sem_unlink(const char *user_name)
{
	char name[SEM_NAME_SIZE];
	struct semaphore *sem;
	unsigned long flags;
	int result = read_name(user_name, name);
	if (result < 0)
		return result;
	flags = lock();
	result = -ENOENT;
	for (sem = semaphores; sem < semaphores + SEM_SLOTS; ++sem)
		if (sem->id && same_name(sem->name, name)) {
			while (sem->first)
				finish_wait(sem, -ENOENT);
			sem->id = 0;
			result = 0;
			break;
		}
	unlock(flags);
	return result;
}
