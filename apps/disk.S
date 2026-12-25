/* Separate SPX stored only on test SATA media, never embedded in the kernel. */
.section .text
    movabs $0x0000200000201000,%rdi
    mov $3,%eax
    mov $message_end-message,%esi
    int $0x81
    cmp $message_end-message,%rax
    jne fail
    xor %edi,%edi
    mov $2,%eax
    int $0x81
fail:
    mov $1,%edi
    mov $2,%eax
    int $0x81
    ud2
.section .data
message: .ascii "LOADED FROM SATA DISK"
message_end:
.section .note.GNU-stack,"",@progbits
