/* 0x5000: E820 count + entries. 0x5800: VBE info. 0x6000: font. */
.code16
.section .text
.global _start
_start:
    movw $KERNEL_SECTORS,left
load:
    mov $packet,%si
    mov $0x80,%dl
    mov $0x42,%ah
    int $0x13
    jc fail
    addw $32,packet+6
    incl packet+8
    decw left
    jnz load

    xor %ebx,%ebx
    movw $0,0x5000
    mov $0x5004,%di
map:
    mov $0xe820,%eax
    mov $0x534d4150,%edx
    mov $24,%ecx
    movl $1,20(%di)
    int $0x15
    jc mapped
    cmp $0x534d4150,%eax
    jne fail
    incw 0x5000
    add $24,%di
    cmpw $64,0x5000
    je mapped
    test %ebx,%ebx
    jnz map
mapped:
    cmpw $0,0x5000
    je fail
    mov $0x1130,%ax
    mov $6,%bh
    int $0x10
    push %es
    pop %ds
    xor %ax,%ax
    mov %ax,%es
    mov %bp,%si
    mov $0x6000,%di
    mov $2048,%cx
    cld
    rep movsw
    mov %ax,%ds
    movl $0,0x5800+40
#ifndef TEXT_ONLY
    mov $0x5400,%di
    movl $0x32454256,(%di)
    mov $0x4f00,%ax
    int $0x10
    cmp $0x4f,%ax
    jne text
    lfs 0x540e,%si
    mov $512,%bp
mode:
    dec %bp
    jz text
    mov %fs:(%si),%cx
    add $2,%si
    cmp $0xffff,%cx
    je text
    mov $0x5800,%di
    push %cx
    push %fs
    push %si
    mov $0x4f01,%ax
    int $0x10
    pop %si
    pop %fs
    pop %cx
    cmp $0x4f,%ax
    jne mode
    mov 0x5800,%ax
    and $0x91,%ax
    cmp $0x91,%ax
    jne mode
    cmpw $800,0x5812
    jne mode
    cmpw $600,0x5814
    jne mode
    cmpb $32,0x5819
    jne mode
    cmpb $16,0x5820
    jne mode
    cmpb $8,0x5822
    jne mode
    cmpb $0,0x5824
    jne mode
    cmpw $3200,0x5810
    jne mode
    mov %cx,%bx
    or $0x4000,%bx
    mov $0x4f02,%ax
    int $0x10
    cmp $0x4f,%ax
    je ready
#endif
text:
    mov $3,%ax
    int $0x10
    movl $0,0x5800+40
ready:
    cli
    in $0x92,%al
    and $0xfe,%al
    or $2,%al
    out %al,$0x92
    lgdt gdtr
    mov %cr0,%eax
    or $1,%al
    mov %eax,%cr0
    ljmpl $8,$protected
fail:
    mov $0xe45,%ax
    mov $7,%bx
    int $0x10
    cli
1:  hlt
    jmp 1b
.balign 8
gdt:
    .quad 0,0x00cf9a000000ffff,0x00cf92000000ffff
gdtr:
    .word 23
    .long gdt
.balign 4
packet:
    .byte 16,0
    .word 1,0,0x1000
    .quad 5
left: .word 0
.code32
protected:
    mov $16,%ax
    mov %ax,%ds
    mov %ax,%es
    mov %ax,%fs
    mov %ax,%gs
    mov %ax,%ss
    mov $0x90000,%esp
    cld
    mov $0x10000,%esi
    mov $0x100000,%edi
    mov $(KERNEL_SECTORS*128),%ecx
    rep movsl
    mov $0x100000,%eax
    jmp *%eax
