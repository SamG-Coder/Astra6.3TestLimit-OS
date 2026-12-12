#include "lib.h"

#define TEST(condition) do { if (!(condition)) { \
    printf(RED "FAIL" RESET " line %d: %s\n",__LINE__,#condition); return 1; } } while (0)
static void pass(const char *s) { printf(TEAL "PASS" RESET "  %s\n",s); }
static int child(char *mode,int output) {
    char *a[]={"selftest",mode,NULL};
    return spawn("/bin/selftest",a,0,output,-1);
}
static bool has_fxsr(void) {
    u32 a,b,c,d;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1));
    return (d&0x03000000)==0x03000000;
}
static int worker(char *mode) {
    if (!strcmp(mode,"spin")) {
        if (has_fxsr()) __asm__ volatile("fninit; xorps %xmm0,%xmm0");
        for (;;) __asm__ volatile("pause");
    }
    if (!strcmp(mode,"fault")) {
        /* A supervisor-only kernel page. This must never be readable here. */
        return *(volatile u32 *)0x100000;
    }
    if (!strcmp(mode,"code")) {
        *(volatile u8 *)0x40000000=0;
        return 1;
    }
    if (!strcmp(mode,"producer")) {
        u8 bytes[1024];
        for (int i=0;i<12;i++) {
            memset(bytes,i,sizeof(bytes));
            if (writefd(1,bytes,sizeof(bytes))!=sizeof(bytes)) return 1;
        }
        return 42;
    }
    return 2;
}
int main(int argc,char **argv) {
    if (argc==2) return worker(argv[1]);
    u16 cs;
    __asm__ volatile("mov %%cs,%0":"=r"(cs));
    TEST((cs&3)==3);
    TEST(SC3(WRITE,1,(void *)0x100000,4)==-INVALID);
    TEST(SC3(READ,0,(void *)0x40000000,1)==-INVALID);
    TEST(SC1(INFO,(void *)0x403ffffc)==-INVALID);
    TEST(SC1(ALLOC,0xffffffff)==0);
    u8 *pages=alloc(8192);
    TEST(pages && !pages[0] && !pages[8191]);
    memset(pages,0x5a,8192);
    TEST(pages[4100]==0x5a);
    pass("ring 3, zeroed pages and checked user buffers");

    Info before,after;
    SC1(INFO,&before);
    int value=123456;
    if (has_fxsr()) __asm__ volatile("movss %0,%%xmm0; fildl %0"::"m"(value));
    int pid=child("spin",1),code;
    TEST(pid>0);
    u32 start=now();
    sleep(6);
    TEST(now()-start>=6);
    bool ran=false;
    for (int i=0;i<MAX_TASKS;i++) {
        Process p;
        if (!SC2(TASK,i,&p) && p.pid==(u32)pid && p.ticks) ran=true;
    }
    TEST(SC1(KILL,pid)==0);
    TEST(waitpid(pid,&code,0)==pid && code==137);
    TEST(ran);
    pass("timer preempted a CPU-bound child and woke its parent");
    if (has_fxsr()) {
        int scalar,vector;
        __asm__ volatile("fistpl %0; movss %%xmm0,%1":"=m"(scalar),"=m"(vector));
        TEST(scalar==value && vector==value);
        pass("x87 and XMM registers preserved across context switches");
    }

    int pair[2];
    TEST(!SC1(PIPE,pair));
    pid=child("producer",pair[1]);
    TEST(pid>0 && !SC1(CLOSE,pair[1]));
    u8 chunk[355];
    int n,all=0;
    while ((n=readfd(pair[0],chunk,sizeof(chunk)))>0) {
        for (int i=0;i<n;i++) { TEST(chunk[i]==all/1024); all++; }
    }
    TEST(n==0 && all==12288);
    TEST(!SC1(CLOSE,pair[0]));
    TEST(waitpid(pid,&code,0)==pid && code==42);
    pass("12 KiB pipe transfer, backpressure, EOF and exit status");

    print("Two intentional user page faults follow.\n");
    for (int i=0;i<2;i++) {
        pid=child(i?"code":"fault",1);
        TEST(pid>0);
        TEST(waitpid(pid,&code,0)==pid && code==142);
    }
    SC1(INFO,&after);
    TEST(before.free==after.free);
    pass("kernel isolation, read-only program text and page reclamation");

    char path[64],target[64];
    int me=SC0(PID);
    fmt(path,sizeof(path),"/.test-%d",me);
    fmt(target,sizeof(target),"/.test-%d/data",me);
    TEST(!SC1(MKDIR,path));
    TEST(!save(target,pages,7001));
    TEST(SC1(REMOVE,path)==-NOTEMPTY);
    TEST(!save(target,"123456789",9));
    TEST(load(target,pages,8)==-TOOBIG);
    TEST(load(target,pages,8192)==9 && crc32(pages,9)==0xcbf43926);
    TEST(!SC1(REMOVE,target));
    TEST(!SC1(REMOVE,path));
    TEST(SC1(REMOVE,"/bin/sh")==-DENIED);
    TEST(SC0(CHECK)>0);
    pass("filesystem commit, overwrite, CRC32 and read-only system files");
    print(BRIGHT "All tests passed." RESET "\n");
    return 0;
}
