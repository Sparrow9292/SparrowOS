/* Deliberate CPL3 exception fixture, not a kernel fault. */
.section .text
    ud2
.section .data
.byte 0
.section .note.GNU-stack,"",@progbits
