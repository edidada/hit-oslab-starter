/* HITOS one-page shared segments. The registry owns one page reference. */
#include <errno.h>
#include <linux/sched.h>

static struct shared_segment {
	int key;
	unsigned long page;
} segments[SHM_SLOTS];

int sys_shmget(int key, unsigned int size, int flags)
{
	int i, free = -1;
	unsigned long page;
	if (size > PAGE_SIZE)
		return -EINVAL;
	for (i = 0; i < SHM_SLOTS; ++i) {
		if (segments[i].page) {
			if (segments[i].key == key)
				return i;
		} else if (free < 0)
			free = i;
	}
	if (!size)
		return -EINVAL;
	if (free < 0 || !(page = get_free_page()))
		return -ENOMEM;
	segments[free].key = key;
	segments[free].page = page;
	return free;
}

long sys_shmat(int id, const void *hint, int flags)
{
	unsigned long offset;
	int result;
	if (id < 0 || id >= SHM_SLOTS || !segments[id].page)
		return -EINVAL;
	offset = SHM_BASE + id * PAGE_SIZE;
	if (offset + PAGE_SIZE > get_limit(0x17) ||
	    current->brk > offset || current->start_stack < offset + PAGE_SIZE)
		return -ENOMEM;
	result = map_shared_page(segments[id].page,
	                         get_base(current->ldt[2]) + offset);
	return result < 0 ? result : (long) offset;
}
