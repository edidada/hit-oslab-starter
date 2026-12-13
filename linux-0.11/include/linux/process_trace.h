#ifndef _LINUX_PROCESS_TRACE_H
#define _LINUX_PROCESS_TRACE_H

struct task_struct;
void process_trace(struct task_struct *task, char event);
void traced_state(struct task_struct *task, long state, char event);
int sync_process_trace(void);

#endif
