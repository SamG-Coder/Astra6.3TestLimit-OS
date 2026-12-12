#include "ui.h"
#define VISIBLE 18
static Entry items[256];
static int count,selection,offset;
static char message[72];

static void scan(void) {
    count=1;
    copystr(items[0].name,"..",sizeof(items[0].name));
    items[0].flags=DIR;
    while (count<(int)ARRAY_LEN(items) && !SC3(LIST,".",count-1,&items[count])) count++;
    selection=max(0,min(selection,count-1));
}
static void draw(void) {
    char path[MAX_PATH],shortpath[61],s[79];
    if (SC1(PWD,path)<0) copystr(path,"?",sizeof(path));
    truncate_text(shortpath,path,60);
    fmt(s,sizeof(s),"FILES   %s",shortpath);
    bar(1,s);
    at(3,1);
    print(TEAL "    Name                                        Type         Size in bytes" RESET EOL);
    offset=max(0,min(offset,selection));
    if (selection>=offset+VISIBLE) offset=selection-VISIBLE+1;
    for (int row=0;row<VISIBLE;row++) {
        int i=offset+row;
        at(4+row,1);
        if (i>=count) { print(EOL); continue; }
        Entry *e=&items[i];
        printf("%s  %s %-43s %-13s %11u" EOL RESET,
               i==selection?SELECT:e->flags&DIR?BLUE:RESET,i==selection?">":" ",
               e->name,e->flags&DIR?"Directory":e->flags&LOCKED?"Read-only":"File",e->size);
    }
    at(23,1);
    if (message[0]) printf(AMBER "  %s" RESET EOL,message);
    else printf("  %d items    " TEAL "Enter" RESET " open    " TEAL "Backspace" RESET " parent    "
                TEAL "R" RESET " rename    " TEAL "D" RESET " delete" EOL,count-1);
    bar(25,"N  New file    M  New folder    F  Refresh    Up / Down  Select    Q  Close");
}
static int prompt(const char *s,char *name) {
    at(23,1);
    printf(TEAL "  %s: " RESET EOL SHOW,s);
    int n=read_line(name,MAX_NAME+1);
    print(HIDE);
    return n;
}
static int edit_file(char *name) {
    char *args[]={"/bin/edit",name,NULL};
    int r=execute(args);
    if (r>0) copystr(message,"Editor closed without opening the file",sizeof(message));
    print(CLEAR HIDE);
    return r;
}
int main(int argc,char **argv) {
    if (!interactive()) return issue("files",-NOTTY);
    if (argc>1) {
        int r=SC1(CHDIR,argv[1]);
        if (r<0) return issue(argv[1],r);
    }
    Mouse m;
    SC1(MOUSE,&m);
    u32 clicks=m.clicks,refresh=now(),clicked=now()-100;
    print(CLEAR HIDE);
    scan();
    draw();
    for (;;) {
        int k=poll();
        SC1(MOUSE,&m);
        if (m.clicks!=clicks) {
            clicks=m.clicks;
            int i=offset+m.y/16-3;
            if (m.x>=0 && m.y>=48 && m.y<48+VISIBLE*16 && i<count) {
                if (i==selection && now()-clicked<45) k='\n';
                selection=i;
                clicked=now();
                draw();
            }
        }
        if (k<0) {
            if (now()-refresh>=HZ) {
                static u32 version;
                Info info;
                SC1(INFO,&info);
                if (version!=info.generation) { version=info.generation; scan(); draw(); }
                refresh=now();
            }
            sleep(3);
            continue;
        }
        message[0]=0;
        Entry *e=&items[selection];
        char name[MAX_NAME+1];
        int r=0;
        if (k=='q' || k==27) return leave();
        if (k==UP) selection=max(0,selection-1);
        if (k==DOWN) selection=min(count-1,selection+1);
        if (k==HOME) selection=0;
        if (k==END) selection=count-1;
        if (k==PGDN) selection=min(count-1,selection+VISIBLE);
        if (k==PGUP) selection=max(0,selection-VISIBLE);
        if (k=='\n' || k==8 || k==RIGHT || k==LEFT) {
            bool parent=k==8 || k==LEFT;
            if (parent || (e->flags&DIR)) {
                r=SC1(CHDIR,parent?"..":e->name);
                if (!r) selection=offset=0;
            } else r=edit_file(e->name);
        }
        if (k=='n' && prompt("New file",name)>0) r=edit_file(name);
        if (k=='m' && prompt("New folder",name)>0) r=SC1(MKDIR,name);
        if (k=='r' && selection && prompt("Rename to",name)>0) r=SC2(MOVE,e->name,name);
        if ((k=='d' || k==DEL) && selection) {
            at(23,1);
            printf(AMBER "  Delete %s?  [y/N]" RESET EOL,e->name);
            if (key()=='y') r=SC1(REMOVE,e->name);
        }
        if (r<0) copystr(message,error(r),sizeof(message));
        scan();
        draw();
    }
}
