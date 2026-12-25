/* Original x86-64 exception entry stubs. */
.section .text
.global isr_base,isr_unexpected,isr_ist_test,isr_spurious7,isr_spurious15
.extern exception_dispatch
isr_base:
isr_0:
    pushq $0
    pushq $0
    jmp isr_common
isr_1:
    pushq $0
    pushq $1
    jmp isr_common
isr_2:
    pushq $0
    pushq $2
    jmp isr_common
isr_3:
    pushq $0
    pushq $3
    jmp isr_common
isr_4:
    pushq $0
    pushq $4
    jmp isr_common
isr_5:
    pushq $0
    pushq $5
    jmp isr_common
isr_6:
    pushq $0
    pushq $6
    jmp isr_common
isr_7:
    pushq $0
    pushq $7
    jmp isr_common
isr_8:
    pushq $8
    jmp isr_common
isr_9:
    pushq $0
    pushq $9
    jmp isr_common
isr_10:
    pushq $10
    jmp isr_common
isr_11:
    pushq $11
    jmp isr_common
isr_12:
    pushq $12
    jmp isr_common
isr_13:
    pushq $13
    jmp isr_common
isr_14:
    pushq $14
    jmp isr_common
isr_15:
    pushq $0
    pushq $15
    jmp isr_common
isr_16:
    pushq $0
    pushq $16
    jmp isr_common
isr_17:
    pushq $17
    jmp isr_common
isr_18:
    pushq $0
    pushq $18
    jmp isr_common
isr_19:
    pushq $0
    pushq $19
    jmp isr_common
isr_20:
    pushq $0
    pushq $20
    jmp isr_common
isr_21:
    pushq $21
    jmp isr_common
isr_22:
    pushq $0
    pushq $22
    jmp isr_common
isr_23:
    pushq $0
    pushq $23
    jmp isr_common
isr_24:
    pushq $0
    pushq $24
    jmp isr_common
isr_25:
    pushq $0
    pushq $25
    jmp isr_common
isr_26:
    pushq $0
    pushq $26
    jmp isr_common
isr_27:
    pushq $0
    pushq $27
    jmp isr_common
isr_28:
    pushq $0
    pushq $28
    jmp isr_common
isr_29:
    pushq $29
    jmp isr_common
isr_30:
    pushq $30
    jmp isr_common
isr_31:
    pushq $0
    pushq $31
    jmp isr_common
isr_unexpected:
    pushq $0
    pushq $255
    jmp isr_common
isr_ist_test:
    pushq $0
    pushq $128
    jmp isr_common
isr_spurious7:
    pushq $0
    pushq $39
    jmp isr_common
isr_spurious15:
    pushq $0
    pushq $47
    jmp isr_common
isr_common:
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
    lea 120(%rsp),%rdi
    mov %rsp,%rbx
    and $-16,%rsp
    call exception_dispatch
    test %eax,%eax
    jnz user_return_kernel
    mov %rbx,%rsp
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
    add $16,%rsp
    iretq
.section .rodata
.balign 4
.global isr_offsets
isr_offsets:
    .long isr_0-isr_base
    .long isr_1-isr_base
    .long isr_2-isr_base
    .long isr_3-isr_base
    .long isr_4-isr_base
    .long isr_5-isr_base
    .long isr_6-isr_base
    .long isr_7-isr_base
    .long isr_8-isr_base
    .long isr_9-isr_base
    .long isr_10-isr_base
    .long isr_11-isr_base
    .long isr_12-isr_base
    .long isr_13-isr_base
    .long isr_14-isr_base
    .long isr_15-isr_base
    .long isr_16-isr_base
    .long isr_17-isr_base
    .long isr_18-isr_base
    .long isr_19-isr_base
    .long isr_20-isr_base
    .long isr_21-isr_base
    .long isr_22-isr_base
    .long isr_23-isr_base
    .long isr_24-isr_base
    .long isr_25-isr_base
    .long isr_26-isr_base
    .long isr_27-isr_base
    .long isr_28-isr_base
    .long isr_29-isr_base
    .long isr_30-isr_base
    .long isr_31-isr_base
.section .note.GNU-stack,"",@progbits
