#include <asm/segment.h>
#include <linux/process_trace.h>
#include <linux/sched.h>
#include <errno.h>

#define TRACE_CAPACITY 2048
static struct trace_record {
	long pid;
	long tick;
	char event;
} records[TRACE_CAPACITY];

static unsigned long head, tail;
static int trace_error, flushing;
static char output[1024];
static struct file *trace_file;

extern int file_write(struct m_inode *, struct file *, char *, int);
/* Emit unsigned 32-bit decimals without the old stack-based varargs macros. */
static char *append_decimal(char *buffer, unsigned long number)
{
	char digits[10];
	int length = 0;
	do {
		digits[length++] = '0' + number % 10;
		number /= 10;
	} while (number);
	while (length)
		*buffer++ = digits[--length];
	return buffer;
}

static int format_record(char *buffer, const struct trace_record *r)
{
	char *end = append_decimal(buffer, r->pid);
	*end++ = '\t';
	*end++ = r->event;
	*end++ = '\t';
	end = append_decimal(end, r->tick);
	*end++ = '\n';
	return end - buffer;
}

static unsigned long lock_trace(void)
{
	unsigned long flags;
	__asm__ volatile ("pushfl; popl %0; cli" : "=r" (flags) : : "memory");
	return flags;
}

static void unlock_trace(unsigned long flags)
{
	__asm__ volatile ("pushl %0; popfl" : : "r" (flags) : "memory", "cc");
}

/* The scheduler and IRQ wakeups only enqueue. Disk I/O may sleep. */
static void enqueue(long pid, char event)
{
	struct trace_record *record;
	if (trace_error == -EIO)
		return;
	if (head - tail == TRACE_CAPACITY) {
		trace_error = -ENOSPC;
		return;
	}
	record = &records[head++ % TRACE_CAPACITY];
	record->pid = pid;
	record->tick = jiffies;
	record->event = event;
}

void process_trace(struct task_struct *p, char event)
{
	unsigned long flags = lock_trace();
	if (task[0]->trace_state == 0) {
		enqueue(0, 'N');
		enqueue(0, 'J');
		enqueue(0, 'R');
		task[0]->trace_state = 'R';
	}
	if (p->trace_state != event) {
		p->trace_state = event;
		enqueue(p->pid, event);
	}
	unlock_trace(flags);
}

void traced_state(struct task_struct *p, long state, char event)
{
	unsigned long flags = lock_trace();
	if (p->state != state) {
		p->state = state;
		if (p != task[0])
			process_trace(p, event);
	}
	unlock_trace(flags);
}

int sync_process_trace(void)
{
	struct file *file;
	unsigned long flags, stop, next, fs;
	int length, written;
	if (current == task[0])
		return 0;
	flags = lock_trace();
	/* PID 1 opens the log after mounting root, then closes its descriptor. */
	if (!trace_file && current->pid == 1 && current->filp[3]) {
		trace_file = current->filp[3];
		++trace_file->f_count;
	}
	file = trace_file;
	if (!file) {
		unlock_trace(flags);
		return -EIO;
	}
	if (flushing || trace_error == -EIO) {
		unlock_trace(flags);
		return trace_error;
	}
	flushing = 1;
	stop = head;
	unlock_trace(flags);
	while (tail != stop) {
		length = 0;
		next = tail;
		while (next != stop && length < sizeof(output) - 32) {
			struct trace_record *r = &records[next++ % TRACE_CAPACITY];
			length += format_record(output + length, r);
		}
		fs = get_fs();
		set_fs(get_ds());
		written = file_write(file->f_inode, file, output, length);
		set_fs(fs);
		flags = lock_trace();
		if (written != length) {
			/* Stop appending if a disk error leaves an incomplete record. */
			trace_error = -EIO;
			unlock_trace(flags);
			break;
		}
		tail = next;
		unlock_trace(flags);
	}
	flags = lock_trace();
	flushing = 0;
	unlock_trace(flags);
	return trace_error;
}
