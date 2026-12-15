#ifndef _LINUX_PROC_H
#define _LINUX_PROC_H

#define PROC_PSINFO 0
#define PROC_HDINFO 1
#define PROC_INODEINFO 2
#define PROC_SWAPINFO 3

struct file;
struct proc_snapshot;

int proc_open(struct file *file, unsigned int node);
void proc_close(struct file *file);
int proc_read(struct file *file, char *buf, int count);
long proc_lseek(struct file *file, long offset, int origin);

#endif
