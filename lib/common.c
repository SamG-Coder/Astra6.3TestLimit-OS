#include "abi.h"

void *memset(void *d, int c, size_t n) {
    u8 *p=d;
    while (n--) *p++=c;
    return d;
}
void *memcpy(void *d, const void *s, size_t n) {
    u8 *p=d;
    const u8 *q=s;
    while (n--) *p++=*q++;
    return d;
}
void *memmove(void *d, const void *s, size_t n) {
    if ((uintptr_t)d <= (uintptr_t)s) return memcpy(d,s,n);
    while (n) {
        n--;
        ((u8 *)d)[n]=((const u8 *)s)[n];
    }
    return d;
}
int memcmp(const void *a, const void *b, size_t n) {
    const u8 *p=a,*q=b;
    while (n--) {
        if (*p!=*q) return *p-*q;
        p++; q++;
    }
    return 0;
}
size_t strlen(const char *s) {
    const char *p=s;
    while (*p) p++;
    return p-s;
}
int strncmp(const char *a, const char *b, size_t n) {
    while (n--) {
        if (*a!=*b || !*a) return (u8)*a-(u8)*b;
        a++; b++;
    }
    return 0;
}
int strcmp(const char *a, const char *b) { return strncmp(a,b,(size_t)-1); }
char *strchr(const char *s, int c) {
    for (;;) {
        if (*s==(char)c) return (char *)s;
        if (!*s++) return NULL;
    }
}
size_t copystr(char *d, const char *s, size_t cap) {
    size_t i=0;
    if (cap) {
        while (i+1<cap && s[i]) { d[i]=s[i]; i++; }
        d[i]=0;
    }
    return i;
}

int vfmt(char *buf, size_t cap, const char *f, va_list args) {
    size_t pos=0;
#define PUT(ch) do { if (pos+1<cap) buf[pos]=(ch); pos++; } while (0)
    while (*f) {
        if (*f!='%') { PUT(*f); f++; continue; }
        f++;
        bool left=*f=='-';
        if (left) f++;
        char pad=*f=='0'?'0':' ';
        int width=0;
        while (*f>='0' && *f<='9') width=width*10+*f++-'0';
        if (!*f) break;
        char spec=*f++, tmp[16], *p=tmp+sizeof(tmp)-1;
        *p=0;
        if (spec=='s') p=va_arg(args,char *);
        else if (spec=='c') *--p=(char)va_arg(args,int);
        else if (spec=='u'||spec=='x'||spec=='d') {
            u32 base=spec=='x'?16:10;
            u32 v=spec=='d'?(u32)va_arg(args,int):va_arg(args,u32);
            bool neg=spec=='d' && (i32)v<0;
            if (neg) v=0u-v;
            do { *--p="0123456789abcdef"[v%base]; v/=base; } while (v);
            if (neg) *--p='-';
        } else *--p=spec;
        width-=(int)strlen(p);
        if (!left) while (width-->0) PUT(pad);
        while (*p) { PUT(*p); p++; }
        while (width-->0) PUT(' ');
    }
    if (cap) buf[pos<cap?pos:cap-1]=0;
    return pos;
#undef PUT
}
int fmt(char *s, size_t n, const char *f, ...) {
    va_list a;
    va_start(a,f);
    int len=vfmt(s,n,f,a);
    va_end(a);
    return len;
}
u32 crc32(const void *data, size_t n) {
    static u32 table[256];
    if (!table[1]) {
        for (u32 i=0;i<256;i++) {
            u32 v=i;
            for (int j=0;j<8;j++) v=(v>>1)^((0u-(v&1))&0xedb88320u);
            table[i]=v;
        }
    }
    u32 crc=~0u;
    const u8 *p=data;
    while (n--) crc=(crc>>8)^table[(crc^*p++)&255];
    return ~crc;
}
const char *error(int result) {
    static const char *const names[]={
        "ok","invalid argument","not found","already exists","not a directory",
        "is a directory","out of space","disk I/O failure","access denied",
        "directory not empty","busy","out of memory","invalid program",
        "no matching child","broken pipe","too large","try again",
        "checksum or format error","no graphical display","no network adapter"
    };
    unsigned e=0u-(unsigned)result;
    return e<ARRAY_LEN(names)?names[e]:"unknown error";
}
