/* Read-only kernel snapshots exposed through Minix proc inodes. */
#include <errno.h>
#include <stdarg.h>
#include <linux/mm.h>
#include <linux/proc.h>
#include <linux/sched.h>
#include <asm/segment.h>

struct proc_snapshot {
	int length;
	char text[PAGE_SIZE - sizeof(int)];
};

/* One header and up to five signed 32-bit decimal values per task. */
typedef char psinfo_page_capacity[(64 + 60 * NR_TASKS <=
	PAGE_SIZE - sizeof(int)) ? 1 : -1];

extern int vsprintf(char *buf, const char *fmt, va_list args);

static int format(char *buf, const char *fmt, ...)
{
	va_list args;
	int length;

	va_start(args,fmt);
	length = vsprintf(buf,fmt,args);
	va_end(args);
	return length;
}

static int psinfo(char *text)
{
	int index, length;
	struct task_struct *process;

	length = format(text,"pid\tstate\tfather\tcounter\tstart_time\n");
	for (index = 0; index < NR_TASKS; index++) {
		process = task[index];
		if (process)
			length += format(text + length,"%ld\t%ld\t%ld\t%ld\t%ld\n",
				process->pid,process->state,process->father,
				process->counter,process->start_time);
	}
	return length;
}

/* Minix reserves bit zero. Count only the entries that can be allocated. */
static int free_entries(struct buffer_head **bitmap, int total)
{
	int bit, available = 0;
	const unsigned char *block;

	for (bit = 1; bit <= total; bit++) {
		block = (const unsigned char *) bitmap[bit / (BLOCK_SIZE * 8)]->b_data;
		if (!(block[(bit / 8) % BLOCK_SIZE] & (1 << (bit % 8))))
			available++;
	}
	return available;
}

static int filesystem_info(char *text, unsigned int node)
{
	struct super_block *super = get_super(ROOT_DEV);
	int total, available;

	if (!super)
		return -ENODEV;
	if (node == PROC_HDINFO) {
		total = super->s_nzones - super->s_firstdatazone;
		available = free_entries(super->s_zmap,total);
		return format(text,"total_blocks: %d\nfree_blocks: %d\nused_blocks: %d\n",
			total,available,total - available);
	}
	total = super->s_ninodes;
	available = free_entries(super->s_imap,total);
	return format(text,"total_inodes: %d\nfree_inodes: %d\nused_inodes: %d\n",
		total,available,total - available);
}

static int swapinfo(char *text)
{
	struct swap_stats st;

	swap_get_stats(&st);
	return format(text,
		"swap_active: %d\n"
		"swap_total_pages: %u\n"
		"swap_used_pages: %u\n"
		"swap_out: %lu\n"
		"swap_in: %lu\n"
		"swap_io_errors: %lu\n"
		"clock_second_chances: %lu\n"
		"clock_scans: %lu\n"
		"free_pages: %d\n",
		st.swap_active,
		st.swap_total_pages,
		st.swap_used_pages,
		st.swap_out,
		st.swap_in,
		st.swap_io_errors,
		st.clock_second_chances,
		st.clock_scans,
		st.free_pages);
}

int proc_open(struct file *file, unsigned int node)
{
	struct proc_snapshot *snapshot;
	int length;

	if (node > PROC_SWAPINFO)
		return -ENODEV;
	snapshot = (struct proc_snapshot *) get_free_page();
	if (!snapshot)
		return -ENOMEM;
	if (node == PROC_PSINFO)
		length = psinfo(snapshot->text);
	else if (node == PROC_SWAPINFO)
		length = swapinfo(snapshot->text);
	else
		length = filesystem_info(snapshot->text,node);
	if (length < 0) {
		free_page((unsigned long) snapshot);
		return length;
	}
	snapshot->length = length;
	file->f_proc = snapshot;
	return 0;
}

void proc_close(struct file *file)
{
	free_page((unsigned long) file->f_proc);
	file->f_proc = 0;
}

int proc_read(struct file *file, char *buf, int count)
{
	struct proc_snapshot *snapshot = file->f_proc;
	int index, remaining = snapshot->length - file->f_pos;

	if (remaining <= 0)
		return 0;
	if (count > remaining)
		count = remaining;
	for (index = 0; index < count; index++)
		put_fs_byte(snapshot->text[file->f_pos + index],buf + index);
	file->f_pos += count;
	return count;
}

long proc_lseek(struct file *file, long offset, int origin)
{
	long base;

	switch (origin) {
	case 0: base = 0; break;
	case 1: base = file->f_pos; break;
	case 2: base = file->f_proc->length; break;
	default: return -EINVAL;
	}
	if (offset < -base || offset > 0x7fffffffL - base)
		return -EINVAL;
	return file->f_pos = base + offset;
}
