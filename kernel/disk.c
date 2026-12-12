#include "kernel.h"

/* Primary ATA, LBA28 PIO. Keep IRQ14 disabled. Bound all status waits. */
#define DATA 0x1f0
#define STATUS 0x1f7
static void settle(void) { for (int i=0;i<4;i++) inb(0x3f6); }
static int wait_status(bool data) {
    for (u32 i=0;i<1000000;i++) {
        u8 s=inb(STATUS);
        if (s==0xff || !s) return -IO;
        if (s&0x80) { pause_cpu(); continue; }
        if (s&0x21) return -IO;
        if (!data || (s&8)) return 0;
        pause_cpu();
    }
    return -IO;
}
static int transfer(u32 lba, u32 count, void *ptr, bool write) {
    if (lba>=DISK_SECTORS || count>DISK_SECTORS-lba || (write && lba<FS_START))
        return -INVALID;
    u8 *p=ptr;
    while (count) {
        u32 batch=count>128?128:count;
        if (wait_status(false)<0) return -IO;
        outb(0x1f6,0xe0|(lba>>24));
        settle();
        outb(0x1f2,batch); outb(0x1f3,lba); outb(0x1f4,lba>>8); outb(0x1f5,lba>>16);
        outb(STATUS,write?0x30:0x20);
        settle();
        for (u32 i=0;i<batch;i++) {
            if (wait_status(true)<0) return -IO;
            u32 words=256;
            if (write) __asm__ volatile("rep outsw":"+S"(p),"+c"(words):"d"(DATA):"memory");
            else __asm__ volatile("rep insw":"+D"(p),"+c"(words):"d"(DATA):"memory");
            settle();
        }
        if (wait_status(false)<0) return -IO;
        count-=batch;
        lba+=batch;
    }
    return 0;
}
int disk_read(u32 lba, u32 count, void *ptr) { return transfer(lba,count,ptr,false); }
int disk_write(u32 lba, u32 count, const void *ptr) { return transfer(lba,count,(void *)ptr,true); }
int disk_flush(void) {
    if (wait_status(false)<0) return -IO;
    outb(STATUS,0xe7);
    settle();
    return wait_status(false);
}
int disk_init(void) {
    u16 id[256];
    outb(0x3f6,2);
    outb(0x1f6,0xa0);
    settle();
    for (int i=2;i<=5;i++) outb(0x1f0+i,0);
    outb(STATUS,0xec);
    settle();
    if (wait_status(true)<0) return -IO;
    u16 *p=id;
    u32 n=256;
    __asm__ volatile("rep insw":"+D"(p),"+c"(n):"d"(DATA):"memory");
    if (!(id[49]&512) || ((u32)id[61]<<16|id[60])!=DISK_SECTORS) return -IO;
    if (disk_read(0,1,id)<0 || memcmp((u8 *)id+440,"ASTR",4)) return -IO;
    return 0;
}
