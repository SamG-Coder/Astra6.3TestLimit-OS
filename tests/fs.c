/* Fault injection at the sector boundary, using the very same filesystem
   code as the kernel. No emulator required for this test. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "fs.h"

static u8 disk[DISK_SECTORS][512],baseline[sizeof(disk)];
static u8 original[MAX_FILE],replacement[MAX_FILE],actual[MAX_FILE];
static int writes=-1,flushes=-1,busy=-1;

bool cwd_busy(int id) { return id==busy; }
int disk_read(u32 lba,u32 count,void *ptr) {
    assert(lba<DISK_SECTORS && count<=DISK_SECTORS-lba);
    memcpy(ptr,disk[lba],count*512);
    return 0;
}
int disk_write(u32 lba,u32 count,const void *ptr) {
    assert(lba>=FS_START && lba<DISK_SECTORS && count<=DISK_SECTORS-lba);
    for (u32 i=0;i<count;i++) {
        if (!writes) return -IO;
        if (writes>0) writes--;
        memcpy(disk[lba+i],(const u8 *)ptr+512*i,512);
    }
    return 0;
}
int disk_flush(void) {
    if (!flushes) return -IO;
    if (flushes>0) flushes--;
    return 0;
}
static void restore(void) {
    memcpy(disk,baseline,sizeof(disk));
    writes=flushes=-1;
    assert(!fs_mount());
}
static void faults(void) {
    assert(!fs_format());
    assert(!fs_save(0,"a",original,1500));
    /* Place a node in the final metadata sector so torn commits are visible. */
    char name[32];
    for (int i=0;i<252;i++) {
        fmt(name,sizeof(name),"item-%d",i);
        assert(!fs_save(0,name,"",0));
    }
    assert(!fs_save(0,"last",original,1500));
    assert(fs_mkdir(0,"extra")==-NOSPACE);
    memcpy(baseline,disk,sizeof(disk));
    for (int cut=0;cut<=35;cut++) {
        restore();
        writes=cut;
        int r=fs_save(0,"last",replacement,1500);
        assert(r==(cut<35?-IO:0));
        assert(!fs_mount());
        assert(fs_load(0,"last",actual,sizeof(actual))==1500);
        assert(!memcmp(actual,cut<35?original:replacement,1500));
        assert(fs_check()==254);
    }
    for (int i=0;i<2;i++) {
        restore();
        flushes=i;
        assert(fs_save(0,"last",replacement,1500)==-IO);
        assert(!fs_mount());
        assert(fs_load(0,"last",actual,sizeof(actual))==1500);
        assert(!memcmp(actual,i?replacement:original,1500));
    }
    restore();
    disk[DATA_START][42]^=1;
    assert(fs_load(0,"a",actual,sizeof(actual))==-CORRUPT);
    assert(fs_check()==-CORRUPT);
    memset(disk[FS_START],0,512);
    memset(disk[FS_START+SLOT_SIZE],0,512);
    assert(fs_mount()==-CORRUPT);
    puts("PASS  36 write boundaries, failed flushes, full directory and corrupt media");
}
static void paths(void) {
    assert(!fs_format());
    assert(!fs_mkdir(0,"//home"));
    int home=fs_dir(0,"/./home/");
    assert(home>0 && fs_dir(home,"..")==0);
    assert(!fs_mkdir(home,"a"));
    assert(!fs_mkdir(home,"a/b"));
    assert(fs_move(home,"a","a/b/a")==-INVALID);
    assert(fs_remove(home,"a")==-NOTEMPTY);
    assert(fs_remove(home,"..")==-INVALID);
    assert(fs_mkdir(home,"bad\nname")==-INVALID);
    assert(fs_mkdir(home,"1234567890123456789012345678901234567890")==-TOOBIG);
    busy=fs_dir(home,"a/b");
    assert(fs_remove(home,"a/b")==-BUSY);
    assert(!fs_move(home,"a/b","/second"));
    char cwd[MAX_PATH];
    assert(!fs_pwd(busy,cwd) && !strcmp(cwd,"/second"));
    assert(!fs_save(busy,"big",original,MAX_FILE));
    assert(fs_load(home,"../second/big",actual,MAX_FILE)==MAX_FILE);
    assert(!memcmp(original,actual,MAX_FILE));
    assert(fs_save(busy,"big",replacement,MAX_FILE+1)==-TOOBIG);
    assert(!fs_lock("/second"));
    assert(fs_remove(busy,"big")==-DENIED);
    assert(fs_save(0,"/second/big",original,1)==-DENIED);
    assert(!fs_mount() && fs_check()==1);
    puts("PASS  paths, busy directories, cycles, locked nodes and maximum file size");
}
int main(void) {
    assert(crc32("123456789",9)==0xcbf43926);
    for (u32 i=0;i<MAX_FILE;i++) { original[i]=i*31; replacement[i]=i*13; }
    faults();
    paths();
}
