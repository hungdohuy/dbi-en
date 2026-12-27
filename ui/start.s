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
