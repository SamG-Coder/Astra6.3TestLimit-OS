.section .start,"ax"
.code32
.global start
start:
    xor %eax,%eax
    mov $__bss,%edi
    mov $__end,%ecx
    sub %edi,%ecx
    rep stosb
    call kmain
1:  cli
    hlt
    jmp 1b

.text
.global load_tables
load_tables:
    mov 4(%esp),%eax
    lgdt (%eax)
    ljmp $8,$1f
1:  mov $16,%ax
    mov %ax,%ds
    mov %ax,%es
    mov %ax,%ss
    mov %ax,%fs
    mov %ax,%gs
    mov $40,%ax
    ltr %ax
    mov 8(%esp),%eax
    lidt (%eax)
    ret

/* Normalise the different exception stack layouts into struct Frame. */
.altmacro
.macro vector num
isr\num:
    .if !(\num==8 || (\num>=10 && \num<=14) || \num==17 || \num==21 || \num==29 || \num==30)
    pushl $0
    .endif
    pushl $\num
    jmp common
.pushsection .rodata
    .long isr\num
.popsection
.endm
.section .rodata
.global vectors
vectors:
.text
.set n,0
.rept 256
    vector %n
    .set n,n+1
.endr

common:
    pushal
    cld
    mov $16,%ax
    mov %ax,%ds
    mov %ax,%es
    mov %ax,%fs
    mov %ax,%gs
    push %esp
    call trap
    jmp restore

.global run_frame
run_frame:
    mov 4(%esp),%eax
restore:
    mov %eax,%esp
    testb $3,44(%esp)
    jz 1f
    mov $35,%ax
    mov %ax,%ds
    mov %ax,%es
    mov %ax,%fs
    mov %ax,%gs
1:  popal
    add $8,%esp
    iret
.section .note.GNU-stack,"",@progbits
