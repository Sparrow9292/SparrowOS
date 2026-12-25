/* Original CPL3 entry, DPL3 interrupt gate ABI and controlled embedded user program. */
.section .text
.global cpu_enter_user,user_syscall_entry,user_return_kernel
.extern user_status,user_syscall_dispatch
.extern user_saved_rsp,user_saved_cr3
.extern user_background_in_cpu,scheduler_user_exit,timer_restore_context
/* Args layout: cr3, ip, stack, pid, previous, probe, next, mode. */
cpu_enter_user:
    push %rbp
    push %rbx
    push %r12
    push %r13
    push %r14
    push %r15
    mov %rsp,user_saved_rsp(%rip)
    mov %cr3,%rax
    mov %rax,user_saved_cr3(%rip)
    mov %rdi,%r11
    mov 0(%r11),%rax
    mov %rax,%cr3
    mov $0x2b,%ax
    mov %ax,%ds
    mov %ax,%es
    /* Mode 3 enables IRQ0 preemption; other finite tests retain IF=0. */
    pushq $0x2b
    pushq 16(%r11)
    cmpq $3,56(%r11)
    je 10f
    cmpq $5,56(%r11)
    jne 8f
10:
    pushq $0x202
    jmp 9f
8:  pushq $2
9:  pushq $0x33
    pushq 8(%r11)
    mov 24(%r11),%rdi
    mov 32(%r11),%rsi
    mov 40(%r11),%rdx
    mov 48(%r11),%rcx
    mov 56(%r11),%r8
    xor %eax,%eax
    xor %ebx,%ebx
    xor %ebp,%ebp
    xor %r9d,%r9d
    xor %r10d,%r10d
    xor %r11d,%r11d
    xor %r12d,%r12d
    xor %r13d,%r13d
    xor %r14d,%r14d
    xor %r15d,%r15d
    iretq

user_syscall_entry:
    cld
    push %rax
    push %rcx
    push %rdx
    push %rbx
    push %rbp
    push %rsi
    push %rdi
    push %r8
    push %r9
    push %r10
    push %r11
    push %r12
    push %r13
    push %r14
    push %r15
    mov %rsp,%rdi
    mov %rsp,%rbx
    and $-16,%rsp
    call user_syscall_dispatch
    test %eax,%eax
    jnz user_return_kernel
    mov %rbx,%rsp
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %r11
    pop %r10
    pop %r9
    pop %r8
    pop %rdi
    pop %rsi
    pop %rbp
    pop %rbx
    pop %rdx
    pop %rcx
    pop %rax
    iretq
user_return_kernel:
    cli
    cmpl $0,user_background_in_cpu(%rip)
    je 7f
    and $-16,%rsp
    call scheduler_user_exit
    mov %rax,%rsp
    jmp timer_restore_context
7:
    mov user_saved_cr3(%rip),%rax
    mov %rax,%cr3
    mov $16,%ax
    mov %ax,%ds
    mov %ax,%es
    mov %ax,%ss
    mov user_saved_rsp(%rip),%rsp
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    pop %rbp
    mov user_status(%rip),%rax
    ret

/* Position-independent, independently created test application.
 * ABI: rax syscall number; rdi/rsi arguments; integer result in rax.
 * 0=getpid, 1=add, 2=exit. The only copied code is this bounded program. */
.balign 16
.global user_program_start,user_program_end,user_kernel_fault,user_kernel_resume
user_program_start:
    mov %rdi,%rbx
    mov %rdx,%r13
    mov %rcx,%r14
    mov %r8,%r15
    movabs $0x0000200000201000,%r12
    mov (%r12),%rax
    cmp %rsi,%rax
    jne user_fail
    mov %cs,%ax
    and $3,%eax
    cmp $3,%eax
    jne user_fail
    xor %eax,%eax
    int $0x81
    cmp %rbx,%rax
    jne user_fail
    cmp $1,%r15
    je user_unexpected
    cmp $2,%r15
    je user_guard_fault
    cmp $3,%r15
    je user_spin
    cmp $4,%r15
    je user_spin
    mov $1,%eax
    mov $12,%edi
    mov $30,%esi
    int $0x81
    cmp $42,%rax
    jne user_fail
    mov $999,%eax
    int $0x81
    cmp $-38,%rax
    jne user_fail
    /* Expected hardware fault when CPL3 reads a known supervisor probe word. */
user_kernel_fault:
    mov (%r13),%rax
    jmp user_fail
user_kernel_resume:
    push %r14
    pop %rax
    cmp %r14,%rax
    jne user_fail
    mov %rax,(%r12)
    mov $2,%eax
    xor %edi,%edi
    int $0x81
/* No voluntary yield, system call, or exit inside this loop. Each process
 * has distinct PID-derived register/stack sentinels and a private counter. */
user_spin:
    movabs $0x7203abcde9187654,%r13
    xor %rbx,%r13
    mov %r13,%r14
    not %r14
    mov %r13,%r9
    mov %r14,%r10
    sub $32,%rsp
    mov %r13,0(%rsp)
    mov %r14,8(%rsp)
    xor %r8d,%r8d
.global user_spin_loop,user_spin_end
user_spin_loop:
    cmp %r13,%r9
    jne user_spin_bad
    cmp %r14,%r10
    jne user_spin_bad
    cmp %r13,0(%rsp)
    jne user_spin_bad
    cmp %r14,8(%rsp)
    jne user_spin_bad
    mov %r13,%rax
    not %rax
    cmp %rax,%r14
    jne user_spin_bad
    inc %r8
    mov %r8,(%r12)
    cmp $4,%r15
    jne 6f
    cmp $100000,%r8
    jae user_spin_bad
6:  pause
    jmp user_spin_loop
user_spin_end:
user_spin_bad:
    ud2
user_unexpected:
    ud2
user_guard_fault:
    movabs $0x0000200000203000,%rax
    mov (%rax),%rax
    jmp user_fail
user_fail:
    mov $2,%eax
    mov $1,%edi
    int $0x81
    ud2
user_program_end:
.section .note.GNU-stack,"",@progbits
