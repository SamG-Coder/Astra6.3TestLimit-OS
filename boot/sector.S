/* The BIOS loads only this sector. Read stage two with INT 13 extensions. */
.code16
.section .text
.global _start
_start:
    ljmp $0, $start
start:
    cli
    xor %ax,%ax
    mov %ax,%ss
    mov $0x7c00,%sp
    mov %ax,%ds
    mov %ax,%es
    cld
    sti
    cmp $0x80,%dl
    jne error
    mov $packet,%si
    mov $0x42,%ah
    int $0x13
    jc error
    ljmp $0,$0x7e00
error:
    mov $message,%si
1:  lodsb
    test %al,%al
    jz 2f
    mov $7,%bx
    mov $0x0e,%ah
    int $0x10
    jmp 1b
2:  cli
    hlt
    jmp 2b
.balign 4
packet:
    .byte 16,0
    .word 4,0x7e00,0
    .quad 1
message: .asciz "Astra needs a BIOS hard disk at drive 80h"
.org 440
    .ascii "ASTR"
.org 510
    .word 0xaa55
