#include "ui.h"

#define W 640
#define H 400
#define BAR_H 40
#define SIZE (W*(H-BAR_H))
static u8 screen[W*H],font[4096],undo[SIZE];
static struct { char magic[4]; u8 pixels[SIZE]; } file;
static u32 palette[256]={
    0xf4f6f4,0x142033,0x4a6586,0x328edb,0x51dfc6,0x70b663,0xf4d967,0xf6a559,
    0xf57972,0xd25186,0x9977da,0xffffff,0x26384e
};
static u8 ink=3;
static int radius=3;
static bool changed,can_undo;
static const char *notice="";

static void label(int x,int y,const char *text) {
    for (;*text && x<=W-8;text++,x+=8) {
        const u8 *ch=font+16*(u8)*text;
        for (int j=0;j<16;j++) for (int i=0;i<8;i++)
            if (ch[j]&(128>>i)) screen[(y+j)*W+x+i]=11;
    }
}
static void draw(void) {
    memset(screen,12,W*BAR_H);
    for (int i=0;i<11;i++) {
        int x=8+i*28;
        for (int j=0;j<24;j++) {
            u8 *p=screen+(j+8)*W+x;
            if (i==ink) memset(p,11,24);
            if (j>=3 && j<21) memset(p+3,i,18);
        }
    }
    char status[48];
    fmt(status,sizeof(status),"Size %d   %s%s",radius,changed?"* ":"",notice);
    label(324,4,status);
    label(324,20,"S Save  U Undo  +/- Pen  C Wipe  Q Quit");
    memcpy(screen+BAR_H*W,file.pixels,SIZE);
    int r=SC2(BLIT,screen,palette);
    if (r<0) quit(issue("paint",r));
}
static void dot(int x,int y,int color) {
    for (int j=-radius;j<=radius;j++) for (int i=-radius;i<=radius;i++) {
        int px=x+i, py=y+j-BAR_H;
        if (i*i+j*j<=radius*radius && (unsigned)px<W && (unsigned)py<H-BAR_H)
            file.pixels[py*W+px]=color;
    }
}
static void stroke(int x,int y,int xx,int yy,int color) {
    int dx=xx-x,dy=yy-y;
    int n=max(max(dx,-dx),max(dy,-dy));
    if (!n) dot(x,y,color);
    for (int i=1;i<=n;i++) dot(x+dx*i/n,y+dy*i/n,color);
}
static void backup(void) {
    memcpy(undo,file.pixels,SIZE);
    can_undo=true;
    changed=true;
    notice="";
}
int main(int argc,char **argv) {
    Info info;
    SC1(INFO,&info);
    if (!info.graphics || !interactive()) return issue("paint",-NOTTY);
    char *path=argc>1?argv[1]:"drawing.ast";
    int n=load(path,&file,sizeof(file));
    if (n==-NOENT) memcpy(file.magic,"AST1",4);
    else if (n<0) return issue(path,n);
    else if (n!=(int)sizeof(file) || memcmp(file.magic,"AST1",4)) return issue(path,-CORRUPT);
    SC1(FONT,font);
    print("Paint is open on the graphical display. Press Q to return.\n");
    draw();
    int lastx=0,lasty=0;
    bool held=false,confirm=false;
    for (;;) {
        int k=poll();
        Mouse m;
        SC1(MOUSE,&m);
        if (k>=0) {
            notice="";
            if (k=='q' || k==27) {
                if (!changed || confirm) break;
                notice="Q again discards edits";
                confirm=true;
            } else {
                confirm=false;
                if (k=='s' || k==CTRL('s')) {
                    int r=save(path,&file,sizeof(file));
                    notice=r<0?error(r):"Saved";
                    if (r>=0) changed=false;
                } else if (k=='u' && can_undo) {
                    memcpy(file.pixels,undo,SIZE);
                    can_undo=false; changed=true;
                } else if (k=='c') {
                    backup(); memset(file.pixels,0,SIZE);
                } else if (k=='+' || k=='=') radius=min(12,radius+1);
                else if (k=='-') radius=max(1,radius-1);
                else if (k>='0' && k<='9') ink=k-'0';
            }
            draw();
        }
        if ((m.buttons&3) && m.x>=0 && m.x<W && m.y>=0 && m.y<H) {
            if (m.y<BAR_H) {
                if (m.x>=8 && m.x<8+11*28) {
                    int selected=(m.x-8)/28;
                    if (ink!=selected) { ink=selected; draw(); }
                }
                held=false;
            } else if (!held || m.x!=lastx || m.y!=lasty) {
                if (!held) { backup(); lastx=m.x; lasty=m.y; confirm=false; }
                stroke(lastx,lasty,m.x,m.y,(m.buttons&2)?0:ink);
                lastx=m.x; lasty=m.y; held=true;
                draw();
            }
        } else held=false;
        sleep(2);
    }
    SC2(BLIT,0,0);
    return 0;
}
