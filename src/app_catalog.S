/* Boot catalog of separately assembled and packaged SPX files.
 * A filesystem driver is not available yet. */
.section .rodata
.balign 16
.global app_hello_start,app_hello_end,app_calc_start,app_calc_end,app_spin_start,app_spin_end,app_fault_start,app_fault_end
app_hello_start: .incbin "build/hello.spx"
app_hello_end:
.balign 16
app_calc_start: .incbin "build/calc.spx"
app_calc_end:
.balign 16
app_spin_start: .incbin "build/spin.spx"
app_spin_end:
.balign 16
app_fault_start: .incbin "build/fault.spx"
app_fault_end:
.section .note.GNU-stack,"",@progbits
