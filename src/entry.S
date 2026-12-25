/* Original handoff: switch to an OS-owned stack before entering the kernel. */
.section .text
.global enter_kernel
.type enter_kernel,@function
enter_kernel:
    cli
    cld
    lea kernel_stack_end(%rip), %rsp
    and $-16, %rsp
    xor %rbp,%rbp
    call kernel_main
1:  cli
    hlt
    jmp 1b
.section .bss
.balign 4096
.global kernel_stack_guard
kernel_stack_guard:
    .skip 4096
kernel_stack_start:
    .skip 65536
.global kernel_stack_end
kernel_stack_end:
.section .note.GNU-stack,"",@progbits
