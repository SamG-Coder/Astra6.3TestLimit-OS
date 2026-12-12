#include "kernel.h"

#define PRESENT 1u
#define WRITE 2u
#define ACCESS 4u
#define FRAME(x) ((x)&~4095u)
#define LIMIT (256u*1024*1024)
#define FRAMES (LIMIT/PAGE)
#define ALIGNED __attribute__((aligned(PAGE)))
static u32 kernel_pd[1024] ALIGNED;
static u32 low[FRAMES] ALIGNED;
static u32 display[1024] ALIGNED;
static u32 pool[FRAMES/32];
static u32 available,total,hint;

typedef struct __attribute__((packed)) {
    uint64_t base,length;
    u32 type,attr;
} Region;

void vm_init(u32 fb) {
    u32 count=*(u16 *)0x5000;
    Region *map=(Region *)0x5004;
    for (u32 i=0;i<FRAMES;i++) {
        u32 p=i*PAGE, mask=1u<<(i%32);
        if (i) low[i]=p|PRESENT|WRITE;
        bool usable=false;
        for (u32 j=0;j<count;j++) {
            Region r=map[j];
            if (r.base>=p+PAGE || r.base+r.length<=p) continue;
            if (r.type!=1) { usable=false; break; }
            if (r.base<=p && r.base+r.length>=p+PAGE) usable=true;
        }
        if (!usable) continue;
        total++;
        if (p<(u32)__end) continue;
        pool[i/32]|=mask;
        available++;
    }
    for (u32 i=0;i<FRAMES/1024;i++)
        kernel_pd[i]=(u32)&low[i*1024]|PRESENT|WRITE;
    if (fb) {
        for (u32 i=0;i<ROUNDUP(800*600*4)/PAGE;i++)
            display[i]=(fb+i*PAGE)|PRESENT|WRITE|0x18;
        kernel_pd[FRAMEBUFFER>>22]=(u32)display|PRESENT|WRITE;
    }
    activate(NULL);
    u32 cr;
    __asm__ volatile("mov %%cr0,%0":"=r"(cr));
    cr|=0x80010000u; /* Paging plus supervisor write protection. */
    __asm__ volatile("mov %0,%%cr0"::"r"(cr):"memory");
}

void vm_info(Info *info) { info->pages=total; info->free=available; }
static u32 directory;
void activate(Space *s) {
    u32 pd=(u32)(s?s->pd:kernel_pd);
    if (directory==pd) return;
    directory=pd;
    set_cr3(pd);
}

static void *take(void) {
    if (!available) return NULL;
    while (!pool[hint]) hint++;
    unsigned bit=__builtin_ctz(pool[hint]);
    pool[hint]&=~(1u<<bit);
    available--;
    void *p=(void *)((hint*32+bit)*PAGE);
    return memset(p,0,PAGE);
}
static void release(u32 addr) {
    u32 i=addr/PAGE;
    pool[i/32]|=1u<<(i%32);
    if (i/32<hint) hint=i/32;
    available++;
}
void *page_get(void) { return take(); }
void page_put(void *page) { release((u32)page); }

void vm_destroy(Space *s) {
    if (s->pt) {
        for (int i=0;i<1024;i++) if (s->pt[i]&PRESENT) release(FRAME(s->pt[i]));
        release((u32)s->pt);
    }
    if (s->pd) release((u32)s->pd);
    memset(s,0,sizeof(*s));
}

bool user_ok(Space *s, u32 va, u32 size, bool write) {
    if (va<USER || va>=TOP || size>TOP-va) return false;
    u32 need=PRESENT|ACCESS|(write?WRITE:0);
    for (u32 p=FRAME(va);p<va+size;p+=PAGE)
        if ((s->pt[(p-USER)/PAGE]&need)!=need) return false;
    return true;
}
static int map_pages(Space *s, u32 va, u32 end, bool write) {
    for (u32 p=FRAME(va);p<end;p+=PAGE) {
        u32 *pte=&s->pt[(p-USER)/PAGE];
        if (*pte) return -NOEXEC;
        void *page=take();
        if (!page) return -NOMEM;
        *pte=(u32)page|PRESENT|ACCESS|(write?WRITE:0);
        s->pages++;
    }
    return 0;
}
u32 vm_alloc(Space *s, u32 count) {
    u32 va=s->brk;
    if (!count || count>(STACK-PAGE-va)/PAGE || count>available) return 0;
    if (map_pages(s,va,va+count*PAGE,true)<0) return 0;
    s->brk+=count*PAGE;
    set_cr3((u32)s->pd);
    return va;
}

typedef struct {
    u8 id[16];
    u16 type,machine;
    u32 version,entry,phoff,shoff,flags;
    u16 size,phsize,phnum,shsize,shnum,shstr;
} Elf;
typedef struct { u32 type,offset,va,pa,filesz,memsz,flags,align; } Segment;

/* Caller disposes of the partially built address space on every failure. */
int elf_load(Space *s, const void *image, u32 len) {
    const Elf *e=image;
    if (len<sizeof(*e) || memcmp(e->id,"\177ELF\1\1\1",7) ||
        e->machine!=3 || e->type!=2 || e->phsize!=sizeof(Segment) ||
        e->phoff>len || e->phnum>(len-e->phoff)/sizeof(Segment)) return -NOEXEC;
    s->pd=take(); s->pt=take();
    if (!s->pd || !s->pt) return -NOMEM;
    memcpy(s->pd,kernel_pd,PAGE);
    s->pd[USER>>22]=(u32)s->pt|PRESENT|WRITE|ACCESS;
    s->pages=2;
    const Segment *list=(const Segment *)((const u8 *)image+e->phoff);
    for (u32 i=0;i<e->phnum;i++) {
        Segment h=list[i];
        if (h.type!=1 || !h.memsz) continue;
        if (h.filesz>h.memsz || h.offset>len || h.filesz>len-h.offset ||
            h.va<USER || h.va>=STACK-PAGE || h.memsz>STACK-PAGE-h.va ||
            (h.flags&3)==3) return -NOEXEC;
        u32 end=h.va+h.memsz;
        int r=map_pages(s,h.va,end,h.flags&2);
        if (r<0) return r;
        if ((h.flags&1) && e->entry>=h.va && e->entry<end) s->entry=e->entry;
        if (end>s->brk) s->brk=ROUNDUP(end);
        for (u32 j=0;j<h.filesz;) {
            u32 addr=h.va+j, offset=addr%PAGE;
            u32 n=PAGE-offset;
            if (n>h.filesz-j) n=h.filesz-j;
            u8 *dest=(u8 *)FRAME(s->pt[(addr-USER)/PAGE]);
            memcpy(dest+offset,(const u8 *)image+h.offset+j,n);
            j+=n;
        }
    }
    if (!s->entry) return -NOEXEC;
    return map_pages(s,STACK,TOP,true);
}
