/* Original full integer-context timer entry and two non-yielding test workers. */
.section .text
.global timer_irq_entry,task_worker_entry,timer_restore_context
.extern scheduler_tick
.extern worker_counts
.extern worker_errors
.extern user_return_kernel
timer_irq_entry:
    cld
    pushq %rax
    pushq %rcx
    pushq %rdx
    pushq %rbx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    mov %rsp,%rdi
    and $-16,%rsp
    call scheduler_tick
    test %rax,%rax
    jz user_return_kernel
    mov %rax,%rsp
timer_restore_context:
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rbx
    popq %rdx
    popq %rcx
    popq %rax
    iretq

/* RDI is worker id 0 or 1. No voluntary yield or call here: only IRQ0 can switch it. */
task_worker_entry:
    mov %rdi,%r15
    movabs $0x7234abcd8910ef01,%r12
    xor %rdi,%r12
    mov %r12,%r13
    not %r13
    mov %r12,%rbx
    sub $32,%rsp
    mov %r13,0(%rsp)
    xor %r8,%r8
1:
    mov %r12,%rax
    not %rax
    cmp %r13,%rax
    jne 2f
    cmp %r12,%rbx
    jne 2f
    cmp %rax,0(%rsp)
    jne 2f
    inc %r8
    lea worker_counts(%rip),%r9
    mov %r8,(%r9,%r15,8)
    pause
    jmp 1b
2:
    lea worker_errors(%rip),%r9
    movq $1,(%r9,%r15,8)
3:
    pause
    jmp 3b
.section .note.GNU-stack,"",@progbits
