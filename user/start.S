.section .start,"ax"
.code32
.global _start
_start:
    xor %ebp,%ebp
    pop %eax
    push %esp
    push %eax
    call main
    push %eax
    call quit
.section .note.GNU-stack,"",@progbits
