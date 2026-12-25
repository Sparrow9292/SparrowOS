/* Standalone original Sparrow application. No imported runtime or relocations. */
.section .text
    ud2 /* Deliberate padding: the SPX header selects entry offset 2. */
    xor %eax,%eax
    int $0x81
    test %rax,%rax
    jle fail
    movabs $0x0000200000201000,%rdi
    cmpq $0,128(%rdi) /* BSS zero-filled by the loader */
    jne fail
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
message: .ascii "HELLO FROM SPARROW APP"
message_end:
.section .note.GNU-stack,"",@progbits
