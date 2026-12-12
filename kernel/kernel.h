#pragma once
#include "fs.h"

static inline void outb(u16 port, u8 b) { __asm__ volatile("outb %0,%1"::"a"(b),"Nd"(port)); }
static inline void outw(u16 port, u16 w) { __asm__ volatile("outw %0,%1"::"a"(w),"Nd"(port)); }
static inline u8 inb(u16 port) { u8 b; __asm__ volatile("inb %1,%0":"=a"(b):"Nd"(port)); return b; }
static inline void pause_cpu(void) { __asm__ volatile("pause"); }
static inline void idle(void) { __asm__ volatile("sti; hlt; cli":::"memory"); }
static inline void set_cr3(u32 addr) { __asm__ volatile("mov %0,%%cr3"::"r"(addr):"memory"); }

typedef struct {
    u32 edi,esi,ebp,esp,ebx,edx,ecx,eax;
    u32 vector,code,eip,cs,flags,useresp,ss;
} Frame;
extern volatile u32 ticks;
extern char __end[];
void arch_init(void);
void kernel_stack(u32);
void run_frame(Frame *) __attribute__((noreturn));
Frame *trap(Frame *);
void serial_init(void);
void serial(char);
int serial_get(void);
void logmsg(const char *, ...) __attribute__((format(printf,1,2)));
void panic(const char *) __attribute__((noreturn));
void power(int);
void rtc(Clock *);
int disk_init(void);
void net_init(void);
void net_poll(void);
int net_info(Link *);
int net_send(const Datagram *);
int net_receive(u16,Datagram *);

#define PAGE 4096u
#define USER 0x40000000u
#define TOP (USER+0x400000u)
#define STACK_PAGES 16
#define STACK (TOP-STACK_PAGES*PAGE)
#define FRAMEBUFFER 0xe0000000u
#define ROUNDUP(x) (((x)+PAGE-1)&~(PAGE-1))
typedef struct {
    u32 *pd,*pt;
    u32 pages,brk,entry;
} Space;
void vm_init(u32 fb);
void *page_get(void);
void page_put(void *);
void vm_info(Info *);
void activate(Space *);
bool user_ok(Space *, u32 va, u32 size, bool write);
u32 vm_alloc(Space *, u32 count);
void vm_destroy(Space *);
int elf_load(Space *, const void *, u32);

#define TTYS 4
#define CANVAS_W (COLS*8)
#define CANVAS_H (ROWS*16)
void console_init(bool graphics);
void tty_write(int tty, const char *, u32);
int tty_read(int tty, u8 *, u32);
bool tty_ready(int tty);
void tty_switch(int tty);
int tty_active(void);
void key_irq(u8 scan);
void mouse_irq(u8 byte);
void poll_console(void);
void mouse_state(int tty, Mouse *);
bool graphics_on(void);
int blit(int tty, const u8 *pixels, const u32 *palette);
void end_blit(int tty);
bool interrupt_group(int tty);
void start_tasks(void) __attribute__((noreturn));
