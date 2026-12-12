#include "ui.h"

/* One byte per column. The index makes vertical navigation independent of
   how much text precedes the visible rows. */
#define HEIGHT 21
#define WIDTH 71
static char *text,*name,display[47],message[72];
static int length,point,top,left,count,*lines,desired=-1;
static bool dirty;
static u32 last_click,capacity;

/* The editor owns its process's entire page arena. Text is followed by an
   aligned line index. Both grow in place as new pages are committed. */
static bool room(u32 bytes,u32 entries) {
    u32 needed=((bytes+4)&~3u)+entries*sizeof(int);
    if (needed<=capacity) return true;
    u32 size=(needed+4095)&~4095u;
    char *next=alloc(size-capacity);
    if (!next || (text && next!=text+capacity)) return false;
    if (!text) text=next;
    capacity=size;
    return true;
}
static void index_lines(void) {
    lines=(int *)(text+((length+4)&~3));
    count=1;
    lines[0]=0;
    for (int i=0;i<length;i++) if (text[i]=='\n') lines[count++]=i+1;
    lines[count]=length+1;
}
static int line_at(int p) {
    int l=0,h=count;
    while (l+1<h) {
        int mid=(l+h)/2;
        if (lines[mid]>p) h=mid; else l=mid;
    }
    return l;
}
static int end(int l) { return lines[l+1]-1; }
static void draw(void) {
    int line=line_at(point),col=point-lines[line];
    if (line<top) top=line;
    if (line>=top+HEIGHT) top=line-HEIGHT+1;
    if (col<left) left=col;
    if (col>=left+WIDTH) left=col-WIDTH+1;
    char buf[80];
    fmt(buf,sizeof(buf),"EDIT   %s%s",display,dirty?"  [modified]":"");
    print(HIDE);
    bar(1,buf);
    for (int i=0;i<HEIGHT;i++) {
        int l=top+i;
        at(3+i,1);
        if (l>=count) { print(EOL); continue; }
        printf("%s%6d  " RESET,line==l?TEAL:BLUE,l+1);
        char row[WIDTH+1];
        int j=0;
        for (int p=lines[l]+left;p<end(l) && j<WIDTH;p++) {
            u8 c=text[p];
            row[j++]=c=='\t'?' ':c>=32 && c<127?c:'.';
        }
        row[j]=0;
        printf("%s" EOL,row);
    }
    at(24,1);
    if (*message) printf(AMBER "  %s" RESET EOL,message);
    else printf(TEAL "  Ln %d/%d   Col %d    " RESET "%d bytes" EOL,line+1,count,col+1,length);
    bar(25,"Ctrl+S  Save    Ctrl+Q  Close    Ctrl+F  Find    PgUp / PgDn  Scroll");
    at(3+line-top,9+col-left);
    print(SHOW);
}
static bool replace(int start,int removed,const char *insert,int n) {
    if ((u32)(length-removed+n)>MAX_FILE) {
        copystr(message,"File size limit reached",sizeof(message));
        return false;
    }
    if (!room(length-removed+n,count+n+1)) {
        copystr(message,"Out of memory. Save your changes before closing.",sizeof(message));
        return false;
    }
    memmove(text+start+n,text+start+removed,length-start-removed);
    memcpy(text+start,insert,n);
    length=length-removed+n;
    text[length]=0;
    point=start+n;
    dirty=true;
    index_lines();
    return true;
}
static void search(void) {
    char query[52];
    at(24,1);
    print(TEAL "  Find: " RESET EOL);
    int n=read_line(query,sizeof(query));
    if (n<=0) return;
    for (int i=1;i<=length;i++) {
        int p=(point+i)%length;
        if (p+n<=length && !memcmp(query,text+p,n)) { point=p; return; }
    }
    copystr(message,"No match",sizeof(message));
}
int main(int argc,char **argv) {
    if (!interactive() || argc!=2) { print("usage: edit FILE (interactive)\n"); return 2; }
    name=argv[1];
    truncate_text(display,name,46);
    Entry e={0};
    int r=SC2(STAT,name,&e);
    if (r<0 && r!=-NOENT) return issue(name,r);
    if (!room(e.size,2)) return issue("edit",-NOMEM);
    length=r==-NOENT?0:load(name,text,e.size);
    if (length<0) return issue(name,length);
    u32 entries=2;
    for (int i=0;i<length;i++) {
        if (!text[i]) { print("Cannot edit binary data\n"); return 1; }
        if (text[i]=='\n') entries++;
    }
    if (!room(length,entries)) return issue("edit",-NOMEM);
    index_lines();
    bool confirm=false;
    Mouse m;
    SC1(MOUSE,&m);
    last_click=m.clicks;
    print(CLEAR);
    draw();
    for (;;) {
        int k=poll();
        SC1(MOUSE,&m);
        if (m.clicks!=last_click) {
            last_click=m.clicks;
            int l=top+m.y/16-2;
            if (m.x>=64 && m.y>=32 && m.y<368 && l<count) {
                point=min(end(l),lines[l]+left+m.x/8-8);
                desired=-1;
                draw();
            }
        }
        if (k<0) { sleep(2); continue; }
        message[0]=0;
        int line=line_at(point);
        if (k==CTRL('q') || k==27) {
            if (!dirty || confirm) return leave();
            copystr(message,"Unsaved changes. Ctrl+Q again to discard or Ctrl+S to save.",sizeof(message));
            confirm=true;
        } else {
            confirm=false;
            if (k==CTRL('s')) {
                int r=save(name,text,length);
                if (!r) dirty=false;
                copystr(message,r<0?error(r):"Saved to disk",sizeof(message));
            } else if (k==CTRL('f')) search();
            else if (k==UP || k==DOWN || k==PGUP || k==PGDN) {
                if (desired<0) desired=point-lines[line];
                int delta=k==UP?-1:k==DOWN?1:k==PGUP?-HEIGHT:HEIGHT;
                line=max(0,min(count-1,line+delta));
                point=min(lines[line]+desired,end(line));
            } else if (k==LEFT && point>0) point--;
            else if (k==RIGHT && point<length) point++;
            else if (k==HOME || k==1) point=lines[line];
            else if (k==END || k==5) point=end(line);
            else if (k==8 && point) replace(point-1,1,"",0);
            else if (k==DEL && point<length) replace(point,1,"",0);
            else if (k=='\t') replace(point,0,"    ",4);
            else if (k=='\n' || (k>=32 && k<127)) {
                char c=k;
                replace(point,0,&c,1);
            }
            if (k!=UP && k!=DOWN && k!=PGUP && k!=PGDN) desired=-1;
        }
        draw();
    }
}
