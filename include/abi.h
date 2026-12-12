#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdarg.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t i32;

#define ARRAY_LEN(x) (sizeof(x)/sizeof((x)[0]))
#define MAX_FILE (256u*1024)
#define MAX_NAME 39
#define MAX_PATH 192
#define MAX_ARGS 24
#define MAX_TASKS 24
#define MAX_FDS 8
#define HZ 100
#define COLS 80
#define ROWS 25
#define DIR 1
#define LOCKED 2

enum Sys {
    SYS_EXIT, SYS_READ, SYS_WRITE, SYS_SPAWN, SYS_WAIT, SYS_SLEEP, SYS_KILL,
    SYS_PIPE, SYS_CLOSE, SYS_FOCUS, SYS_PID, SYS_TICKS, SYS_ALLOC, SYS_TASK,
    SYS_INFO, SYS_CHDIR, SYS_PWD, SYS_LIST, SYS_STAT, SYS_LOAD, SYS_SAVE,
    SYS_MKDIR, SYS_REMOVE, SYS_MOVE, SYS_CLOCK, SYS_POWER, SYS_MOUSE, SYS_CHECK,
    SYS_POLL, SYS_TTY, SYS_BLIT, SYS_FONT, SYS_NET, SYS_SEND, SYS_RECEIVE
};

enum Error {
    INVALID=1, NOENT, EXISTS, NOTDIR, ISDIR, NOSPACE, IO, DENIED, NOTEMPTY,
    BUSY, NOMEM, NOEXEC, NOCHILD, BROKEN, TOOBIG, AGAIN, CORRUPT, NOTTY, NONET
};
enum State { UNUSED, READY, SLEEP, INPUT, WAIT, READING, WRITING, ZOMBIE };
enum Key {
    UP=128, DOWN, LEFT, RIGHT, HOME, END, DEL, PGUP, PGDN
};
typedef struct {
    char name[MAX_NAME+1];
    u32 size, flags;
} Entry;
typedef struct {
    u32 pid, parent, group, state, pages, ticks, tty;
    char name[MAX_NAME+1];
} Process;
typedef struct {
    u32 pages, free, sectors, available, nodes, files, generation, graphics;
} Info;
typedef struct { u32 year, month, day, hour, minute, second; } Clock;
typedef struct { int x, y, buttons; u32 clicks; } Mouse;
typedef struct { u32 ip, tx, rx, dropped; u8 mac[6]; } Link;
typedef struct { u32 ip; u16 port,len; u8 bytes[1024]; } Datagram;

void *memset(void *, int, size_t);
void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
int memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
char *strchr(const char *, int);
size_t copystr(char *, const char *, size_t);
int fmt(char *, size_t, const char *, ...) __attribute__((format(printf,3,4)));
int vfmt(char *, size_t, const char *, va_list);
u32 crc32(const void *, size_t);
const char *error(int);
