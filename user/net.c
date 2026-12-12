#include "lib.h"

static int usage(void) {
    print("usage: net | net send 10.0.0.N PORT MESSAGE | net recv PORT\n");
    return 2;
}
int main(int argc,char **argv) {
    Link link;
    int r=SC1(NET,&link);
    if (r<0) return issue("net",r);
    if (argc==1) {
        printf("RTL8139  10.0.0.%u/24  %02x:%02x:%02x:%02x:%02x:%02x\n",
               link.ip&255,link.mac[0],link.mac[1],link.mac[2],link.mac[3],link.mac[4],link.mac[5]);
        printf("Frames  sent %u  received %u  dropped %u\n",link.tx,link.rx,link.dropped);
        return 0;
    }
    Datagram d={0};
    if (argc==3 && !strcmp(argv[1],"recv")) {
        int port=number(argv[2]);
        if (port<1 || port>65535) return usage();
        while ((r=SC2(RECEIVE,port,&d))==-AGAIN) sleep(2);
        if (r<0) return issue("net",r);
        printf("10.0.0.%u  ",d.ip&255);
        for (int i=0;i<d.len;i++) if (d.bytes[i]<32 || d.bytes[i]>126) d.bytes[i]='.';
        writefd(1,d.bytes,d.len);
        print("\n");
        return 0;
    }
    if (argc>=5 && !strcmp(argv[1],"send") && !strncmp(argv[2],"10.0.0.",7)) {
        int id=number(argv[2]+7),port=number(argv[3]);
        if (id<1 || id>254 || port<1 || port>65535) return usage();
        d.ip=0x0a000000|id; d.port=port;
        for (int i=4;i<argc;i++) {
            u32 len=strlen(argv[i]);
            if (d.len+len+(i>4)>sizeof(d.bytes)) return issue("net",-TOOBIG);
            if (i>4) d.bytes[d.len++]=' ';
            memcpy(d.bytes+d.len,argv[i],len); d.len+=len;
        }
        for (int j=0;j<10;j++) {
            r=SC1(SEND,&d);
            if (r!=-AGAIN) return issue("net",r);
            sleep(10);
        }
        print("No reply from the local peer\n");
        return 1;
    }
    return usage();
}
