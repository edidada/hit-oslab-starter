/* Switch between the saved kernel stacks of two tasks on one CPU. */
.text
.globl switch_kernel_stack
.type switch_kernel_stack,@function
switch_kernel_stack:
	pushfl
	cli
	pushl %ebp
	pushl %ebx
	pushl %esi
	pushl %edi
	push %ds
	push %es
	push %fs
	push %gs

	# Nine saved words, then the return address and five C arguments.
	movl 40(%esp),%eax
	movl %esp,(%eax)
	movl 44(%esp),%edx
	movl 48(%esp),%ecx
	lldt 52(%esp)
	movl 56(%esp),%eax
	movl %eax,kernel_tss+4	# Architectural ESP0 offset in the shared TSS.
	movl %ecx,current
	movl %edx,%esp

	cmpl %ecx,last_task_used_math
	je .Lmath_owner
	movl %cr0,%eax
	orl $8,%eax
	movl %eax,%cr0
	jmp .Lrestore
.Lmath_owner:
	clts
.Lrestore:
	pop %gs
	pop %fs
	pop %es
	pop %ds
	popl %edi
	popl %esi
	popl %ebx
	popl %ebp
	popfl
	ret
.size switch_kernel_stack,.-switch_kernel_stack
