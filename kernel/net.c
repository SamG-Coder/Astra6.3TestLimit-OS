#include "kernel.h"

/* Optional RTL8139 on PCI bus zero. One isolated IPv4 /24, no gateway. */
#define LAN 0x0a000000u
#define RX_SIZE 8192u
#define MAX_PACKET 1514u
#define DMA __attribute__((aligned(256)))
static u16 io;
static Link link;
static u8 rx[RX_SIZE+2048] DMA, tx[4][1536] DMA;
static u32 rx_at,tx_at;
static struct { u8 mac[6]; u32 time; bool valid; } neighbors[256];
static Datagram pending[8];
static u32 queued;

static u16 inw(u16 port) {
    u16 v; __asm__ volatile("inw %1,%0":"=a"(v):"Nd"(port)); return v;
}
static u32 inl(u16 port) {
    u32 v; __asm__ volatile("inl %1,%0":"=a"(v):"Nd"(port)); return v;
}
static void outl(u16 port,u32 v) { __asm__ volatile("outl %0,%1"::"a"(v),"Nd"(port):"memory"); }
static u32 pci(u32 slot,u32 reg) {
    outl(0xcf8,0x80000000|(slot<<11)|reg);
    return inl(0xcfc);
}
static bool configure(void) {
    outb(io+0x52,0);
    outb(io+0x37,0x10);
    int budget=100000;
    while ((inb(io+0x37)&0x10) && --budget) pause_cpu();
    if (!budget) return false;
    rx_at=tx_at=0;
    outw(io+0x3c,0);           /* Poll on timer ticks. */
    outl(io+0x30,(u32)rx);
    outb(io+0x37,0x0c);
    outl(io+0x44,0x78a);       /* Physical match, broadcast, continuous wrap. */
    outl(io+0x40,0x03000700);
    outw(io+0x38,0xfff0);
    return true;
}
void net_init(void) {
    for (u32 slot=0;slot<32;slot++) {
        if (pci(slot,0)!=0x813910ec) continue;
        u32 bar=pci(slot,0x10);
        if (!(bar&1) || !(bar&0xfffc) || bar>0xffff) return;
        u16 command=pci(slot,4);
        outw(0xcfc,command|5); /* Bus mastering and I/O space. */
        io=bar&0xfffc;
        if (!configure()) { io=0; return; }
        for (int i=0;i<6;i++) link.mac[i]=inb(io+i);
        u8 id=link.mac[5];
        link.ip=LAN|((id && id<255)?id:1);
        logmsg("RTL8139 10.0.0.%u/24\n",link.ip&255);
        return;
    }
}
int net_info(Link *out) {
    if (!io) return -NONET;
    *out=link;
    return 0;
}

static u16 get16(const u8 *p) { return ((u16)p[0]<<8)|p[1]; }
static u32 get32(const u8 *p) { return ((u32)get16(p)<<16)|get16(p+2); }
static void put16(u8 *p,u16 n) { p[0]=n>>8; p[1]=n; }
static void put32(u8 *p,u32 n) { put16(p,n>>16); put16(p+2,n); }
static u16 checksum(const u8 *p,u32 size,u32 seed) {
    while (size>=2) { seed+=get16(p); p+=2; size-=2; }
    if (size) seed+=*p<<8;
    while (seed>>16) seed=(seed&65535)+(seed>>16);
    return (u16)~seed;
}
static u32 pseudo(const u8 *ip,u32 len) {
    return get16(ip+12)+get16(ip+14)+get16(ip+16)+get16(ip+18)+17+len;
}
static bool local(u32 addr) {
    return (addr&0xffffff00)==LAN && addr!=LAN && addr!=LAN+255 && addr!=link.ip;
}
static int transmit(const u8 *frame,u32 len) {
    u32 slot=tx_at%4, reg=io+0x10+slot*4;
    if (!(inl(reg)&0x2000)) return -AGAIN;
    memcpy(tx[slot],frame,len);
    if (len<60) { memset(tx[slot]+len,0,60-len); len=60; }
    outl(io+0x20+slot*4,(u32)tx[slot]);
    outl(reg,len);
    tx_at++;
    link.tx++;
    return 0;
}
static void arp(u32 target,const u8 *mac) {
    u8 msg[42]={0};
    if (mac) memcpy(msg,mac,6);
    else memset(msg,255,6);
    memcpy(msg+6,link.mac,6);
    put16(msg+12,0x806);
    put16(msg+14,1); put16(msg+16,0x800);
    msg[18]=6; msg[19]=4;
    put16(msg+20,mac?2:1);
    memcpy(msg+22,link.mac,6);
    put32(msg+28,link.ip);
    if (mac) memcpy(msg+32,mac,6);
    put32(msg+38,target);
    transmit(msg,sizeof(msg));
}

int net_send(const Datagram *d) {
    if (!io) return -NONET;
    if (!local(d->ip) || d->len>sizeof(d->bytes) || !d->port) return -INVALID;
    u32 id=d->ip&255;
    if (!neighbors[id].valid || ticks-neighbors[id].time>60*HZ) {
        arp(d->ip,NULL);
        return -AGAIN;
    }
    u8 frame[14+20+8+1024],*ip=frame+14,*udp=ip+20;
    u32 len=d->len+8;
    memcpy(frame,neighbors[id].mac,6);
    memcpy(frame+6,link.mac,6);
    put16(frame+12,0x800);
    memset(ip,0,28);
    ip[0]=0x45;
    put16(ip+2,len+20);
    put16(ip+4,link.tx);
    put16(ip+6,0x4000);
    ip[8]=64; ip[9]=17;
    put32(ip+12,link.ip); put32(ip+16,d->ip);
    put16(ip+10,checksum(ip,20,0));
    put16(udp,d->port); put16(udp+2,d->port); put16(udp+4,len);
    memcpy(udp+8,d->bytes,d->len);
    u16 sum=checksum(udp,len,pseudo(ip,len));
    put16(udp+6,sum?sum:0xffff);
    return transmit(frame,len+34);
}

static void receive(const u8 *frame,u32 bytes) {
    if (bytes<42) return;
    if (get16(frame+12)==0x806) {
        if (get32(frame+14)!=0x00010800 || get16(frame+18)!=0x0604 ||
            get32(frame+38)!=link.ip || memcmp(frame+6,frame+22,6)) return;
        u32 from=get32(frame+28), id=from&255, op=get16(frame+20);
        if (!local(from) || (op!=1 && op!=2)) return;
        memcpy(neighbors[id].mac,frame+22,6);
        neighbors[id].time=ticks;
        neighbors[id].valid=true;
        if (op==1) arp(from,frame+22);
        return;
    }
    if (get16(frame+12)!=0x800) return;
    const u8 *ip=frame+14,*udp=ip+20;
    u32 from=get32(ip+12), len=get16(udp+4);
    if (ip[0]!=0x45 || ip[9]!=17 || (get16(ip+6)&0x3fff) || checksum(ip,20,0) ||
        !local(from) || get32(ip+16)!=link.ip || len<8 || len>1032 ||
        len+20!=get16(ip+2) || len+34>bytes || !get16(udp+2) ||
        (get16(udp+6) && checksum(udp,len,pseudo(ip,len)))) return;
    if (queued==ARRAY_LEN(pending)) {
        memmove(pending,pending+1,(--queued)*sizeof(*pending));
        link.dropped++;
    }
    Datagram *msg=&pending[queued++];
    memset(msg,0,sizeof(*msg));
    msg->ip=from; msg->port=get16(udp+2); msg->len=len-8;
    memcpy(msg->bytes,udp+8,msg->len);
}

void net_poll(void) {
    if (!io) return;
    u16 status=inw(io+0x3e);
    if (status) outw(io+0x3e,status);
    /* The 8139 prefixes each received frame with flags and length including FCS. */
    for (int i=0;i<16 && !(inb(io+0x37)&1);i++) {
        __asm__ volatile("":::"memory");
        u8 *p=rx+rx_at;
        u32 n=p[2]|(p[3]<<8);
        if (n==0xfff0) break;
        if (!(p[0]&1) || n<18 || n>MAX_PACKET+4) {
            link.dropped++;
            if (!configure()) io=0;
            return;
        }
        receive(p+4,n-4);
        link.rx++;
        rx_at=((rx_at+n+7)&~3u)%RX_SIZE;
        outw(io+0x38,rx_at-16);
    }
}
int net_receive(u16 port,Datagram *out) {
    if (!io) return -NONET;
    for (u32 i=0;i<queued;i++) if (pending[i].port==port) {
        *out=pending[i];
        queued--;
        memmove(&pending[i],&pending[i+1],(queued-i)*sizeof(*pending));
        return 0;
    }
    return -AGAIN;
}
