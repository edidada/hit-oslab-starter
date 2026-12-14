#ifndef _LINUX_KERNEL_STACK_H
#define _LINUX_KERNEL_STACK_H

struct task_struct;

/* Stack order in switch_kernel_stack, from the saved ESP upward. */
struct kernel_switch_frame {
	unsigned long gs, fs, es, ds;
	unsigned long edi, esi, ebx, ebp, flags;
	void (*resume)(void);
};

void switch_kernel_stack(unsigned long *old_stack, unsigned long new_stack,
			 struct task_struct *next, unsigned long next_ldt,
			 unsigned long next_esp0);
void ret_from_sys_call(void);

#endif
