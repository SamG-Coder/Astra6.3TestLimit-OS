#include "kernel.h"

#define W 800
#define H 600
#define X 80
#define Y 106
#define INK 0x101b2b
#define WHITE 0xeaf3fa
#define AQUA 0x66e4ca
#define SLATE 0x223448
#define GREY 0x91abc3
#define GOLD 0xffbd70
#define QUEUE 256

typedef struct { u8 ch,attr; } Cell;
typedef struct {
    Cell cells[ROWS*COLS];
    int x,y,escape,params[4],param;
    u8 attr,keys[QUEUE];
    u32 head,count;
    bool hide,canvas,repaint;
    u8 *pixels[ROUNDUP(CANVAS_H*CANVAS_W)/PAGE];
    u32 palette[256];
    Mouse mouse;
} Terminal;
static Terminal terms[TTYS];
static int active;
static bool graphics,initialized;
static volatile u32 *const fb=(volatile u32 *)FRAMEBUFFER;
static volatile u16 *const vga=(volatile u16 *)0xb8000;
static int mx=758,my=478,drawx,drawy;
static bool pointer,mouse_ok,moved;
static u32 under[16*12];
static const u32 colors[]={
    INK,0xf58085,0x92e6a2,GOLD,0x79aef7,0xd9aff5,AQUA,0xd7e4f0,
    SLATE,0xff9898,0xb4f7a6,0xffdb93,0xa5cbff,0xe4c7ff,0x97f9ef,WHITE
};
static const char *const names[]={"Terminal","Files","Monitor","Notes"};

bool graphics_on(void) { return graphics; }
int tty_active(void) { return active; }
static void rect(int x,int y,int w,int h,u32 c) {
    for (int j=y;j<y+h;j++)
        for (int i=x;i<x+w;i++) fb[j*W+i]=c;
}
static void panel(int x,int y,int w,int h,u32 c) {
    rect(x+4,y,w-8,2,c);
    rect(x+2,y+2,w-4,2,c);
    rect(x,y+4,w,h-8,c);
    rect(x+2,y+h-4,w-4,2,c);
    rect(x+4,y+h-2,w-8,2,c);
}
static void glyph(int x,int y,u8 ch,u32 fg,u32 bg) {
    const u8 *bits=(u8 *)0x6000+16*ch;
    for (int row=0;row<16;row++) {
        volatile u32 *target=fb+(y+row)*W+x;
        for (int col=0;col<8;col++) target[col]=(bits[row]&(128>>col))?fg:bg;
    }
}
static void label(int x,int y,const char *s,u32 fg,u32 bg) {
    while (*s) { glyph(x,y,*s++,fg,bg); x+=8; }
}
static void hide_pointer(void) {
    if (!pointer) return;
    for (int j=0;j<16 && drawy+j<H;j++)
        for (int i=0;i<12 && drawx+i<W;i++)
            fb[(drawy+j)*W+drawx+i]=under[j*12+i];
    pointer=false;
}
static void show_pointer(void) {
    if (!graphics || !mouse_ok || pointer) return;
    static const u16 shape[]={0x800,0xc00,0xe00,0xf00,0xf80,0xfc0,0xfe0,0xff0,
                              0xff8,0xffc,0xfe0,0xde0,0x8f0,0x0f0,0x078,0x030};
    drawx=mx; drawy=my;
    for (int j=0;j<16 && my+j<H;j++) for (int i=0;i<12 && mx+i<W;i++) {
        volatile u32 *p=fb+(my+j)*W+mx+i;
        under[j*12+i]=*p;
        u16 bit=0x800>>i;
        if (shape[j]&bit) {
            bool inside=j && j<15 && (shape[j-1]&shape[j+1]&bit) &&
                        (shape[j]&(bit<<1)) && (shape[j]&(bit>>1));
            *p=inside?0xffffff:0x05121c;
        }
    }
    pointer=true;
}

static void draw_time(void) {
    Clock c;
    rtc(&c);
    char s[32];
    fmt(s,sizeof(s),"%04u-%02u-%02u    %02u:%02u:%02u",c.year,c.month,c.day,c.hour,c.minute,c.second);
    label(600,8,s,WHITE,INK);
}
static void desktop(void) {
    /* A small skyline drawn once at mode set. No wallpaper bitmap or refresh loop. */
    rect(0,0,W,32,INK);
    for (int y=32;y<H;y++) {
        int n=(y-32)*100/568;
        u32 color=((31+n)<<16)|((64+n)<<8)|(94+n);
        rect(0,y,W,1,color);
    }
    for (int x=0;x<W;x++) {
        int a=(x+63)%207, b=(x+35)%161;
        int ridge=318+(a<104?a:207-a)+x/9;
        int coast=428+(b<81?b:161-b)-x/13;
        rect(x,ridge,1,H-ridge,0x355c78);
        rect(x,coast,1,H-coast,0x24445c);
        rect(x,500+(x%91)/3,1,H-500-(x%91)/3,0x183044);
    }
    for (int i=0;i<96;i++) {
        int x=(i*631+17)%W,y=(i*i*13+45)%245+36;
        rect(x,y,2,1,0x8fb9cd);
    }
    for (int i=0;i<7;i++) rect(20+6-i,9+i*2,2+i*2,2,AQUA);
    rect(25,19,4,4,INK);
    label(46,8,"A S T R A",WHITE,INK);
    label(142,8,"/  0.1",GREY,INK);
    draw_time();
    panel(58,60,692,470,0x11273a);
    panel(54,54,692,470,INK);
    panel(54,540,692,44,INK);
}
static void chrome(void) {
    panel(54,54,692,38,SLATE);
    rect(54,82,692,10,SLATE);
    label(80,66,names[active],WHITE,SLATE);
    char s[48];
    fmt(s,sizeof(s),"Workspace 0%d",active+1);
    label(624,66,s,GREY,SLATE);
    for (int i=0;i<TTYS;i++) {
        int x=60+i*171;
        u32 bg=i==active?AQUA:INK;
        panel(x,546,166,32,bg);
        fmt(s,sizeof(s),"F%d",i+1);
        label(x+20,554,s,i==active?0x195355:GREY,bg);
        label(x+52,554,names[i],i==active?INK:WHITE,bg);
    }
}

static void paint_cell(Terminal *t,int at) {
    if (t!=&terms[active] || t->canvas || t->repaint) return;
    Cell cell=t->cells[at];
    int fg=cell.attr&15, bg=cell.attr>>4;
    if (graphics)
        glyph(X+at%COLS*8,Y+at/COLS*16,cell.ch,colors[fg],colors[bg]);
    else {
        static const u8 index[]={0,4,2,6,1,5,3,7,8,12,10,14,9,13,11,15};
        vga[at]=cell.ch|(index[fg]<<8)|((index[bg]&7)<<12);
    }
}
static void draw_cursor(Terminal *t) {
    if (t!=&terms[active] || t->canvas) return;
    if (graphics) {
        if (!t->hide) rect(X+t->x*8,Y+t->y*16+14,8,2,AQUA);
    } else {
        int at=t->hide?0xffff:t->y*COLS+t->x;
        outb(0x3d4,14); outb(0x3d5,at>>8); outb(0x3d4,15); outb(0x3d5,at);
    }
}
static void refresh(Terminal *t) {
    t->repaint=false;
    if (t!=&terms[active]) return;
    if (t->canvas) {
        for (int j=0;j<CANVAS_H;j++) for (int i=0;i<CANVAS_W;i++) {
            int at=j*CANVAS_W+i;
            fb[(Y+j)*W+X+i]=t->palette[t->pixels[at/PAGE][at%PAGE]];
        }
    } else for (int i=0;i<ROWS*COLS;i++) paint_cell(t,i);
}
int blit(int id,const u8 *pixels,const u32 *palette) {
    if (!graphics) return -NOTTY;
    Terminal *t=&terms[id];
    if (!t->canvas) {
        for (u32 i=0;i<ARRAY_LEN(t->pixels);i++) {
            t->pixels[i]=page_get();
            if (!t->pixels[i]) {
                while (i) page_put(t->pixels[--i]);
                return -NOMEM;
            }
        }
    }
    hide_pointer();
    t->canvas=true;
    for (u32 i=0;i<ARRAY_LEN(t->pixels);i++) {
        u32 left=CANVAS_H*CANVAS_W-i*PAGE;
        memcpy(t->pixels[i],pixels+i*PAGE,left>PAGE?PAGE:left);
    }
    memcpy(t->palette,palette,sizeof(t->palette));
    refresh(t); show_pointer();
    return 0;
}
void end_blit(int id) {
    Terminal *t=&terms[id];
    if (t->canvas) {
        hide_pointer();
        for (u32 i=0;i<ARRAY_LEN(t->pixels);i++) page_put(t->pixels[i]);
        t->canvas=false;
        refresh(t); draw_cursor(t);
        show_pointer();
    }
}
static void clear_cells(Terminal *t,int first,int count) {
    for (int i=first;i<first+count;i++) t->cells[i]=(Cell){' ',t->attr};
}
static int clamp(int v,int limit) { return v<0?0:v>=limit?limit-1:v; }
static void escape(Terminal *t,int c) {
    int a=t->params[0], b=t->params[1], n=a?a:1;
    if (c=='m') {
        for (int i=0;i<=t->param;i++) {
            int m=t->params[i];
            if (!m) t->attr=7;
            else if (m==1) t->attr|=8;
            else if (m>=30 && m<=37) t->attr=(t->attr&0xf0)|(m-30);
            else if (m>=90 && m<=97) t->attr=(t->attr&0xf0)|(m-82);
            else if (m>=40 && m<=47) t->attr=(t->attr&15)|((m-40)<<4);
            else if (m==100) t->attr=(t->attr&15)|128;
        }
    } else if (c=='H' || c=='f') {
        t->y=clamp(a-1,ROWS); t->x=clamp(b-1,COLS);
    } else if (c=='J' && a==2) {
        clear_cells(t,0,ROWS*COLS);
        t->x=t->y=0;
        t->repaint=true;
    } else if (c=='K') {
        int start=t->y*COLS+(a==2?0:t->x);
        int end=(t->y+1)*COLS;
        clear_cells(t,start,end-start);
        for (int i=start;i<end;i++) paint_cell(t,i);
    } else if (c=='D') t->x=clamp(t->x-n,COLS);
    else if (c=='C') t->x=clamp(t->x+n,COLS);
    else if (c=='A') t->y=clamp(t->y-n,ROWS);
    else if (c=='B') t->y=clamp(t->y+n,ROWS);
    else if (c=='l' && a==25) t->hide=true;
    else if (c=='h' && a==25) t->hide=false;
}
static void put(Terminal *t,u8 c) {
    if (c==27) { t->escape=1; return; }
    if (t->escape==1) {
        t->escape=c=='['?2:0;
        memset(t->params,0,sizeof(t->params));
        t->param=0;
        return;
    }
    if (t->escape==2) {
        int *arg=&t->params[t->param];
        if (c>='0' && c<='9') { if (*arg<1000) *arg=*arg*10+c-'0'; }
        else if (c==';' && t->param<3) t->param++;
        else if (c!='?') { t->escape=0; escape(t,c); }
        return;
    }
    if (c=='\r') t->x=0;
    else if (c=='\n') { t->x=0; t->y++; }
    else if (c=='\b') { if (t->x) t->x--; }
    else if (c=='\t') t->x=(t->x+4)&~3;
    else if (c>=32) {
        int at=t->y*COLS+t->x;
        t->cells[at]=(Cell){c,t->attr};
        paint_cell(t,at);
        t->x++;
    }
    if (t->x>=COLS) { t->x=0; t->y++; }
    if (t->y==ROWS) {
        memmove(t->cells,t->cells+COLS,(ROWS-1)*COLS*sizeof(Cell));
        clear_cells(t,(ROWS-1)*COLS,COLS);
        t->y--;
        t->repaint=true;
    }
}
void tty_write(int id,const char *s,u32 n) {
    if (!initialized) return;
    Terminal *t=&terms[id];
    if (id==active) { hide_pointer(); paint_cell(t,t->y*COLS+t->x); }
    for (u32 i=0;i<n;i++) {
        if (id==active) serial(s[i]);
        put(t,s[i]);
    }
    /* A multi-line write may scroll hundreds of times. Render only the
       final set of visible rows, once per call. */
    if (t->repaint) refresh(t);
    if (id==active) { draw_cursor(t); show_pointer(); }
}
void tty_switch(int tty) {
    if (active==tty) return;
    hide_pointer();
    active=tty;
    Terminal *t=&terms[tty];
    if (graphics) chrome();
    refresh(t); draw_cursor(t);
    show_pointer();
    logmsg("\033[0m\033[2J\033[H");
    for (int y=0;y<ROWS;y++) {
        int end=COLS;
        while (end && t->cells[y*COLS+end-1].ch==' ') end--;
        for (int i=0;i<end;i++) serial(t->cells[y*COLS+i].ch);
        if (y+1<ROWS) serial('\n');
    }
    logmsg("\033[%d;%dH",t->y+1,t->x+1);
}
int tty_read(int tty,u8 *out,u32 len) {
    Terminal *t=&terms[tty];
    if (len>t->count) len=t->count;
    for (u32 i=0;i<len;i++) out[i]=t->keys[t->head++%QUEUE];
    t->count-=len;
    return len;
}
bool tty_ready(int tty) { return terms[tty].count!=0; }
static void key(u8 c) {
    Terminal *t=&terms[active];
    if (c==3 && interrupt_group(active)) return;
    if (c==20) { tty_switch((active+1)%TTYS); return; }
    if (c && t->count<QUEUE) t->keys[(t->head+t->count++)%QUEUE]=c;
}
void key_irq(u8 scan) {
    static const char normal[]="\0\0331234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'\x60\0\\zxcvbnm,./\0*\0 ";
    static const char shifted[]="\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\n\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";
    static bool ctrl,caps,ext;
    static u8 shifts;
    if (scan==224) { ext=true; return; }
    bool down=!(scan&128), e0=ext;
    ext=false;
    int sc=scan&127;
    if (sc==42 || sc==54) {
        int bit=sc==42?1:2;
        if (down) shifts|=bit; else shifts&=~bit;
    } else if (sc==29) ctrl=down;
    else if (down) {
        if (sc==58) caps=!caps;
        else if (sc>=59 && sc<=62) tty_switch(sc-59);
        else if (e0 || sc>=71) {
            switch (sc) {
                case 28:key('\n');break;
                case 71:key(HOME);break;
                case 72:key(UP);break;
                case 73:key(PGUP);break;
                case 75:key(LEFT);break;
                case 77:key(RIGHT);break;
                case 79:key(END);break;
                case 80:key(DOWN);break;
                case 81:key(PGDN);break;
                case 83:key(DEL);break;
            }
        } else if ((u32)sc<sizeof(normal)) {
            u8 c=normal[sc];
            if (c>='a' && c<='z') {
                if (ctrl) c-='a'-1;
                else if (caps!=!!shifts) c-=32;
            } else if (shifts) c=shifted[sc];
            key(c);
        }
    }
}

static bool ps2_wait(bool read) {
    for (u32 i=0;i<100000;i++) {
        u8 s=inb(0x64);
        if (read?(s&1):!(s&2)) return true;
        pause_cpu();
    }
    return false;
}
static bool ps2_send(u16 port,u8 value) {
    if (!ps2_wait(false)) return false;
    outb(port,value); return true;
}
static bool mouse_init(void) {
    if (!ps2_send(0x64,0xa8) || !ps2_send(0x64,0x20) || !ps2_wait(true)) return false;
    u8 config=inb(0x60);
    if (!ps2_send(0x64,0x60) || !ps2_send(0x60,(config|3)&~0x20)) return false;
    if (!ps2_send(0x64,0xd4) || !ps2_send(0x60,0xf4) || !ps2_wait(true)) return false;
    return inb(0x60)==0xfa;
}
void mouse_irq(u8 data) {
    static u8 packet[3],n,last;
    if (!mouse_ok || (!n && !(data&8))) return;
    packet[n++]=data;
    if (n<3) return;
    n=0;
    if (packet[0]&0xc0) return;
    mx=clamp(mx+packet[1]-((packet[0]&16)?256:0),W);
    my=clamp(my-packet[2]+((packet[0]&32)?256:0),H);
    moved=true;
    u8 buttons=packet[0]&7;
    if ((buttons&1) && !(last&1)) {
        if (my>=540 && my<584 && mx>=60 && mx<744) tty_switch((mx-60)/171);
        else if (mx>=X && mx<X+CANVAS_W && my>=Y && my<Y+CANVAS_H) terms[active].mouse.clicks++;
    }
    last=buttons;
    terms[active].mouse.buttons=buttons;
}
void mouse_state(int id,Mouse *out) {
    *out=terms[id].mouse;
    out->x=id==active?mx-X:-1;
    out->y=id==active?my-Y:-1;
    if (id!=active) out->buttons=0;
}
static void serial_input(void) {
    static int esc, number;
    static u32 since;
    int c;
    for (int n=0;n<64 && (c=serial_get())>=0;n++) {
        if (esc==1 && (c=='[' || c=='O')) { esc=2; number=0; continue; }
        if (esc==2) {
            if (c>='0' && c<='9') { if (number<1000) number=number*10+c-'0'; continue; }
            esc=0;
            if (c>='A' && c<='D') key((u8[]){UP,DOWN,RIGHT,LEFT}[c-'A']);
            else if (c>='P' && c<='S') tty_switch(c-'P');
            else if (c=='H') key(HOME);
            else if (c=='F') key(END);
            else if (c=='~' && number<7) key((u8[]){0,HOME,0,DEL,END,PGUP,PGDN}[number]);
            continue;
        }
        if (esc) { key(27); esc=0; }
        if (c==27) { esc=1; since=ticks; }
        else key(c==127?8:c=='\r'?'\n':c);
    }
    if (esc && ticks-since>4) { esc=0; key(27); }
}
void poll_console(void) {
    static u32 last;
    serial_input();
    if (!graphics) return;
    if (ticks-last>=HZ) { hide_pointer(); draw_time(); last=ticks; }
    if (moved) { hide_pointer(); moved=false; }
    show_pointer();
}
void console_init(bool use_fb) {
    graphics=use_fb;
    for (int i=0;i<TTYS;i++) {
        terms[i].attr=7;
        clear_cells(&terms[i],0,ROWS*COLS);
    }
    if (graphics) { desktop(); chrome(); mouse_ok=mouse_init(); }
    refresh(terms);
    draw_cursor(terms);
    initialized=true;
}
