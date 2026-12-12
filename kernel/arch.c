#include "kernel.h"

typedef struct __attribute__((packed)) { u16 limit; u32 address; } Descriptor;
typedef struct __attribute__((packed)) { u16 low,selector; u8 zero,flags; u16 high; } Gate;
static uint64_t gdt[]={
    0,0x00cf9a000000ffffull,0x00cf92000000ffffull,
    0x00cffa000000ffffull,0x00cff2000000ffffull,0
};
static Gate idt[256];
static u32 tss[26];
extern u32 vectors[256];
extern void load_tables(Descriptor *,Descriptor *);

void kernel_stack(u32 addr) { tss[1]=addr; }
void arch_init(void) {
    u32 base=(u32)tss;
    tss[2]=16;
    tss[25]=sizeof(tss)<<16;
    kernel_stack(0x90000);
    gdt[5]=(sizeof(tss)-1)|((uint64_t)(base&0xffffff)<<16)|
           (0x89ull<<40)|((uint64_t)(base>>24)<<56);
    for (int i=0;i<256;i++) {
        idt[i]=(Gate){vectors[i],8,0,i==128?0xee:0x8e,vectors[i]>>16};
    }
    Descriptor gd={sizeof(gdt)-1,(u32)gdt}, id={sizeof(idt)-1,(u32)idt};
    load_tables(&gd,&id);
    /* Remap 8259s. Enable PIT, PS/2 keyboard, cascade and mouse only. */
    outb(0x20,0x11); outb(0xa0,0x11);
    outb(0x21,32);   outb(0xa1,40);
    outb(0x21,4);    outb(0xa1,2);
    outb(0x21,1);    outb(0xa1,1);
    outb(0x21,0xf8); outb(0xa1,0xef);
    u16 divisor=1193182/HZ;
    outb(0x43,0x36);
    outb(0x40,divisor&255); outb(0x40,divisor>>8);
}

#define COM 0x3f8
static bool uart;
void serial_init(void) {
    outb(COM+7,0x55);
    if (inb(COM+7)!=0x55 || inb(COM+5)==0xff) return;
    uart=true;
    outb(COM+1,0); outb(COM+3,0x80);
    outb(COM,1); outb(COM+1,0); outb(COM+3,3);
    outb(COM+2,0xc7); outb(COM+4,0x0b);
}
void serial(char c) {
    if (!uart) return;
    if (c=='\n') serial('\r');
    for (int i=0;i<10000;i++) if (inb(COM+5)&0x20) { outb(COM,c); break; }
}
int serial_get(void) { return uart && (inb(COM+5)&1)?inb(COM):-1; }
void logmsg(const char *format, ...) {
    char s[256];
    va_list args;
    va_start(args,format);
    vfmt(s,sizeof(s),format,args);
    va_end(args);
    for (char *p=s;*p;p++) serial(*p);
}
void panic(const char *why) {
    logmsg("\nPANIC: %s\n",why);
    tty_write(0,"\nPANIC: ",8);
    tty_write(0,why,strlen(why));
    for (;;) __asm__ volatile("cli; hlt");
}
void power(int reboot) {
    disk_flush();
    if (reboot) {
        for (u32 i=0;i<100000 && (inb(0x64)&2);i++) pause_cpu();
        outb(0x64,0xfe);
        Descriptor empty={0,0};
        __asm__ volatile("lidt %0; int3"::"m"(empty));
    }
    outw(0x604,0x2000);
    outw(0xb004,0x2000);
    outw(0x4004,0x3400);
    for (;;) __asm__ volatile("cli; hlt");
}

static u8 cmos(u8 index) {
    outb(0x70,index);
    return inb(0x71);
}
static u8 decode(u8 value, u8 mode) {
    return (mode&4)?value:(value>>4)*10+(value&15);
}
void rtc(Clock *t) {
    for (int attempts=0;attempts<3;attempts++) {
        for (u32 i=0;i<10000 && (cmos(10)&128);i++) pause_cpu();
        u8 mode=cmos(11), s=cmos(0), h=cmos(4);
        t->second=decode(s,mode);
        t->minute=decode(cmos(2),mode);
        t->hour=decode(h&127,mode);
        if (!(mode&2)) t->hour=t->hour%12+((h&128)?12:0);
        t->day=decode(cmos(7),mode);
        t->month=decode(cmos(8),mode);
        t->year=2000+decode(cmos(9),mode);
        if (s==cmos(0)) break;
    }
}

void kmain(void) {
    serial_init();
    logmsg("\nAstra 0.1 | x86 protected mode\n");
    arch_init();
    u32 fb=*(volatile u32 *)0x5828;
    if ((fb&4095) || fb<0x10000000 || fb>0xffc00000) fb=0;
    vm_init(fb);
    console_init(fb!=0);
    net_init();
    if (disk_init()<0) panic("Expected Astra primary IDE disk");
    if (fs_mount()<0) panic("Neither filesystem snapshot is valid");
    Info info;
    vm_info(&info);
    fs_info(&info);
    logmsg("RAM %u KiB free | %s | AFS generation %u\n",info.free*4,
           fb?"800x600":"VGA text",info.generation);
    start_tasks();
}
