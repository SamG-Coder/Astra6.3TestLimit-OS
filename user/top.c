#include "ui.h"

static void meter(int row,const char *label,u32 used,u32 total) {
    int width=32;
    int n=total?(int)(used*width/total):0;
    at(row,1);
    printf("  %-8s " TEAL,label);
    for (int i=0;i<width;i++) print(i<n?"#":"-");
    printf(RESET "  %7u / %7u KiB" EOL,used,total);
}
int main(void) {
    if (!interactive()) return issue("top",-NOTTY);
    const char *states[]={"-","ready","sleep","input","wait","read","write","zombie"};
    int skip=0;
    print(CLEAR HIDE);
    for (;;) {
        Info info;
        SC1(INFO,&info);
        u32 seconds=now()/HZ;
        char header[78];
        fmt(header,sizeof(header),"SYSTEM MONITOR                             Uptime   %u:%02u:%02u",
            seconds/3600,(seconds/60)%60,seconds%60);
        bar(1,header);
        meter(3,"Memory",(info.pages-info.free)*4,info.pages*4);
        meter(4,"Disk",(info.sectors-info.available)/2,info.sectors/2);
        at(6,1);
        print(TEAL "    PID   TTY   STATE        RAM KiB    CPU ticks    PROGRAM" RESET);
        int row=7,seen=0;
        for (int i=0;i<MAX_TASKS;i++) {
            Process p;
            if (SC2(TASK,i,&p)<0 || seen++<skip || row>23) continue;
            at(row++,1);
            char name[25];
            truncate_text(name,p.name,24);
            printf(" %6u %5u   %-8s %10u   %10u    %s" EOL,
                   p.pid,p.tty+1,states[p.state],p.pages*4,p.ticks,name);
        }
        while (row<=23) { at(row++,1); print(EOL); }
        bar(25,"Up / Down  Scroll    Q  Close                  CPU time is in 10 ms ticks");
        for (int j=0;j<25;j++) {
            int k=poll();
            if (k=='q' || k==27) return leave();
            if (k==UP || k==DOWN) {
                skip=max(0,min(seen-17,skip+(k==UP?-1:1)));
                break;
            }
            sleep(4);
        }
    }
}
