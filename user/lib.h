#pragma once
#include "abi.h"

#define CLEAR "\033[0m\033[2J\033[H"
#define HIDE "\033[?25l"
#define SHOW "\033[?25h"
#define RESET "\033[0m"
#define DIM "\033[90m"
#define BLUE "\033[34m"
#define TEAL "\033[36m"
#define AMBER "\033[33m"
#define RED "\033[31m"
#define BRIGHT "\033[97m"
#define BAR "\033[100;97m"
#define SELECT "\033[46;30m"
#define EOL "\033[K"
#define CTRL(c) ((c)-'a'+1)

static inline int call(int n,u32 a,u32 b,u32 c,u32 d,u32 e) {
    __asm__ volatile("int $0x80":"+a"(n):"b"(a),"c"(b),"d"(c),"S"(d),"D"(e):"memory","cc");
    return n;
}
#define SC0(n) call(SYS_##n,0,0,0,0,0)
#define SC1(n,a) call(SYS_##n,(u32)(a),0,0,0,0)
#define SC2(n,a,b) call(SYS_##n,(u32)(a),(u32)(b),0,0,0)
#define SC3(n,a,b,c) call(SYS_##n,(u32)(a),(u32)(b),(u32)(c),0,0)

static inline int readfd(int fd,void *buf,u32 n) { return SC3(READ,fd,buf,n); }
static inline int waitpid(int pid,int *code,int poll) { return SC3(WAIT,pid,code,poll); }
static inline int load(const char *s,void *buf,u32 n) { return SC3(LOAD,s,buf,n); }
static inline int save(const char *s,const void *buf,u32 n) { return SC3(SAVE,s,buf,n); }
static inline int spawn(const char *path,char **argv,int in,int out,int group) {
    return call(SYS_SPAWN,(u32)path,(u32)argv,in,out,group);
}
static inline void sleep(u32 ticks) { SC1(SLEEP,ticks); }
static inline int key(void) { u8 k; return readfd(0,&k,1)==1?k:-1; }
static inline int poll(void) { u8 k; return SC3(POLL,0,&k,1)==1?k:-1; }
static inline u32 now(void) { return SC0(TICKS); }
static inline void *alloc(u32 bytes) { return (void *)SC1(ALLOC,(bytes+4095)/4096); }
void quit(int) __attribute__((noreturn));
int writefd(int,const void *,int);
void print(const char *);
void printf(const char *,...) __attribute__((format(printf,1,2)));
int issue(const char *what,int r);
int number(const char *);
int execute(char **);
int read_line(char *,int);
