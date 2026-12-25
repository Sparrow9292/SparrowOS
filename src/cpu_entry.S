/* Original CPU entry helpers and exact fault-probe recovery addresses. */
.section .text
.global cpu_load_gdt
cpu_load_gdt:
    lgdt (%rdi)
    pushq $8
    lea 1f(%rip),%rax
    pushq %rax
    lretq
1:
    mov $16,%ax
    mov %ax,%ds
    mov %ax,%es
    mov %ax,%ss
    xor %eax,%eax
    mov %ax,%fs
    mov %ax,%gs
    lldt %ax
    mov $24,%ax
    ltr %ax
    ret
.global vm_probe_write,vm_write_fault,vm_write_resume
vm_probe_write:
vm_write_fault:
    movb $0xaa,(%rdi)
    xor %eax,%eax
    ret
vm_write_resume:
    mov $1,%eax
    ret
.global vm_probe_read,vm_read_fault,vm_read_resume
vm_probe_read:
vm_read_fault:
    movb (%rdi),%al
    xor %eax,%eax
    ret
vm_read_resume:
    mov $1,%eax
    ret
.global vm_probe_nx,vm_nx_resume
vm_probe_nx:
    call *%rdi
    xor %eax,%eax
    ret
vm_nx_resume:
    add $8,%rsp
    mov $1,%eax
    ret
.section .note.GNU-stack,"",@progbits
