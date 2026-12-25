/* Original CPL3 entry, DPL3 interrupt gate ABI and controlled embedded user program. */
.section .text
.global cpu_enter_user,user_syscall_entry,user_return_kernel
.extern user_status,user_syscall_dispatch
.extern user_saved_rsp,user_saved_cr3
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
    /* User IF=0, IOPL=0. Only our finite embedded tests are run at this stage. */
    pushq $0x2b
    pushq 16(%r11)
    pushq $2
    pushq $0x33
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
