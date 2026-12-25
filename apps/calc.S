/* Independent calculator application using the Sparrow ABI. */
.section .text
    mov $1,%eax
    mov $12,%edi
    mov $30,%esi
    int $0x81
    cmp $42,%rax
    jne fail
    /* Three hostile pointer/length requests must fail without a kernel fault. */
    mov $3,%eax
    xor %edi,%edi
    mov $1,%esi
    int $0x81
    cmp $-14,%rax
    jne fail
    mov $3,%eax
    movabs $0x00002000002010ff,%rdi
    mov $2,%esi
    int $0x81
    cmp $-14,%rax
    jne fail
    mov $3,%eax
    movabs $0x0000200000201000,%rdi
    mov $65,%esi
    int $0x81
    cmp $-22,%rax
    jne fail
    /* Convert actual computed result to two decimal digits in writable data. */
    mov $1,%eax
    mov $12,%edi
    mov $30,%esi
    int $0x81
    xor %edx,%edx
    mov $10,%ecx
    div %ecx
    add $48,%al
    add $48,%dl
    movabs $0x0000200000201000,%rdi
    mov %al,13(%rdi)
    mov %dl,14(%rdi)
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
message: .ascii "CALC RESULT: 00"
message_end:
.section .note.GNU-stack,"",@progbits
