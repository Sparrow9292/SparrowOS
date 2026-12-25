/* Bounded by kernel timer; no voluntary yield or exit. */
.section .text
1:  pause
    jmp 1b
.section .data
.byte 0
.section .note.GNU-stack,"",@progbits
