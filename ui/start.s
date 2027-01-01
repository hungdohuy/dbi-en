// The places where DBI jumps to, in the order of ENTRY in tools/new_look.py
    .section .start, "ax"
    .globl _start
_start:
    b ui_present
    b ui_cell
    b ui_image
    b ui_touch
    b ui_screen
    b ui_fill
    b ui_rotate
    b copy_text
copy_text:                      // from x1 to x0, with the zero at the end; changes only x1 to x3
    mov x3, x0
1:  ldrb w2, [x1], #1
    strb w2, [x3], #1
    cbnz w2, 1b
    ret
