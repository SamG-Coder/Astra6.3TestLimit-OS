#include "lib.h"

/* The linker shares one on-disk executable across the small shell utilities. */
static char *buffer;
static int usage(const char *how) { printf("usage: %s\n",how); return 2; }
static int getfile(const char *path) {
    int n=load(path,buffer,MAX_FILE);
    if (n>=0) buffer[n]=0;
    return n;
}
static int collect(int n) {
    bool terminal=SC1(TTY,0);
    while (n<= (int)MAX_FILE) {
        int r=readfd(0,buffer+n,terminal?1:MAX_FILE+1-n);
        if (r<0) return r;
        if (!r || (terminal && buffer[n]==4)) { buffer[n]=0; return n; }
        if (terminal) writefd(1,buffer+n,1);
        n+=r;
    }
    return -TOOBIG;
}
static int show_stat(const char *path) {
    Entry e;
    int r=SC2(STAT,path,&e);
    if (r<0) return issue(path,r);
    printf("%s  %s  %u bytes  %s\n",e.name,e.flags&DIR?"directory":"file",
           e.size,e.flags&LOCKED?"read-only":"writable");
    return 0;
}
static int list(const char *path) {
    Entry e;
    int r=SC2(STAT,path,&e);
    if (r<0) return issue(path,r);
    if (!(e.flags&DIR)) return show_stat(path);
    for (int i=0;(r=SC3(LIST,path,i,&e))==0;i++)
        printf("%s%s  %7u  %s%s\n",e.flags&DIR?"d":"-",e.flags&LOCKED?"r-":"rw",
               e.size,e.name,e.flags&DIR?"/":"");
    return r==-NOENT?0:issue(path,r);
}
static int processes(void) {
    static const char *const states[]={"-","ready","sleep","input","wait","read","write","zombie"};
    print(" PID  PPID  TTY   STATE      KiB   TICKS   PROGRAM\n");
    for (int i=0;i<MAX_TASKS;i++) {
        Process p;
        if (!SC2(TASK,i,&p))
            printf("%4u %5u %4u   %-7s %6u %7u   %s\n",p.pid,p.parent,p.tty+1,
                   states[p.state],p.pages*4,p.ticks,p.name);
    }
    return 0;
}

static int write_text(int argc,char **argv,bool append,bool from_pipe) {
    const char *name=argv[1];
    int n=append?getfile(name):0;
    if (n==-NOENT) n=0;
    if (n<0) return issue(name,n);
    if (from_pipe) {
        n=collect(n);
        if (n<0) return issue(name,n);
    } else {
        for (int i=2;i<argc;i++) {
            int size=strlen(argv[i]);
            if ((u32)(n+size+2)>MAX_FILE) return issue(name,-TOOBIG);
            if (i!=2) buffer[n++]=' ';
            memcpy(buffer+n,argv[i],size);
            n+=size;
        }
        if ((u32)n==MAX_FILE) return issue(name,-TOOBIG);
        buffer[n++]='\n';
    }
    return issue(name,save(name,buffer,n));
}
static int echo(int argc,char **argv) {
    for (int i=1;i<argc;i++) {
        if (i>1) print(" ");
        print(argv[i]);
    }
    print("\n");
    return 0;
}
static bool contains(const char *text,const char *sub) {
    int n=strlen(sub);
    if (!n) return true;
    for (;*text;text++) if (!strncmp(text,sub,n)) return true;
    return false;
}
static int sort_lines(char **s,int count) {
    /* Bottom-up merge sort avoids recursion on long lists. */
    char **tmp=alloc(count*sizeof(char *));
    if (count && !tmp) return issue("sort",-NOMEM);
    for (int gap=1;gap<count;gap*=2) {
        for (int left=0;left<count;left+=gap*2) {
            int mid=left+gap<count?left+gap:count;
            int end=mid+gap<count?mid+gap:count;
            int a=left,b=mid;
            for (int k=left;k<end;k++)
                tmp[k]=a<mid && (b==end || strcmp(s[a],s[b])<=0)?s[a++]:s[b++];
        }
        memcpy(s,tmp,count*sizeof(char *));
    }
    for (int i=0;i<count;i++) { print(s[i]); print("\n"); }
    return 0;
}

#define IS(x) (!strcmp(cmd,(x)))
static int filter(const char *cmd,int argc,char **argv) {
    bool param=IS("grep") || IS("head");
    if (param && argc<2) return usage("grep TEXT [file] | head COUNT [file]");
    int k=param?2:1;
    int n=argc>k?getfile(argv[k]):collect(0);
    if (n<0) return issue(cmd,n);
    if (IS("upper") || IS("lower")) {
        bool up=IS("upper");
        for (int i=0;i<n;i++) {
            char c=buffer[i];
            if (up && c>='a' && c<='z') buffer[i]-=32;
            if (!up && c>='A' && c<='Z') buffer[i]+=32;
        }
        return issue(cmd,writefd(1,buffer,n));
    }
    if (IS("wc")) {
        int lines=0,words=0;
        bool prev=false;
        for (int i=0;i<n;i++) {
            if (buffer[i]=='\n') lines++;
            bool word=(u8)buffer[i]>32;
            if (word && !prev) words++;
            prev=word;
        }
        printf("%d lines  %d words  %d bytes\n",lines,words,n);
        return 0;
    }
    bool sorting=IS("sort");
    int limit=IS("head")?number(argv[1]):(int)MAX_FILE;
    if (limit<0) return usage("head COUNT [file]");
    char **lines=sorting?alloc((n+1)*sizeof(char *)):NULL;
    if (sorting && !lines) return issue(cmd,-NOMEM);
    int count=0;
    for (char *p=buffer;p<buffer+n && count<limit;) {
        char *next=strchr(p,'\n');
        if (next) *next++=0;
        if (sorting) lines[count++]=p;
        else if (!IS("grep") || contains(p,argv[1])) {
            print(p); print("\n"); count++;
        }
        if (!next) break;
        p=next;
    }
    return sorting?sort_lines(lines,count):0;
}
static int bench(void) {
    for (u32 i=0;i<MAX_FILE;i++) buffer[i]=(char)i;
    u32 start=now(),sum=0,iterations=0;
    do {
        buffer[0]=(char)iterations++;
        sum^=crc32(buffer,MAX_FILE);
    } while (now()-start<100);
    u32 elapsed=now()-start;
    printf("CRC32  %u KiB in %u ticks  %u KiB/s  checksum %08x\n",
           iterations*256,elapsed,iterations*256*HZ/elapsed,sum);
    return 0;
}
int main(int argc,char **argv) {
    const char *cmd=argv[0], *arg=argv[1];
    Info info;
    if (IS("echo")) return echo(argc,argv);
    if (IS("pwd")) {
        char buf[MAX_PATH];
        int r=SC1(PWD,buf);
        if (r<0) return issue(cmd,r);
        printf("%s\n",buf); return 0;
    }
    if (IS("ls")) return list(arg?arg:".");
    if (IS("ps")) return processes();
    if (IS("uname")) { print("Astra 0.1 i686\n"); return 0; }
    if (IS("date")) {
        Clock c;
        SC1(CLOCK,&c);
        printf("%04u-%02u-%02u %02u:%02u:%02u RTC\n",c.year,c.month,c.day,c.hour,c.minute,c.second);
        return 0;
    }
    if (IS("uptime")) {
        u32 s=now()/HZ;
        printf("%u:%02u:%02u\n",s/3600,(s/60)%60,s%60); return 0;
    }
    if (IS("free")) {
        SC1(INFO,&info);
        printf("RAM  %u KiB usable  %u KiB free  %u KiB reserved or in use\n",
               info.pages*4,info.free*4,(info.pages-info.free)*4);
        return 0;
    }
    if (IS("df")) {
        SC1(INFO,&info);
        printf("AFS  %u KiB data  %u KiB free  %u/%u nodes  generation %u\n",
               info.sectors/2,info.available/2,info.files,info.nodes,info.generation);
        return 0;
    }
    if (IS("check")) {
        int r=SC0(CHECK);
        if (r<0) return issue("AFS",r);
        printf("AFS verified %d files\n",r);
        return 0;
    }
    if (IS("seq") || IS("sleep") || IS("kill")) {
        int n=arg?number(arg):-1;
        if (n<0) return usage("seq COUNT | sleep SECONDS | kill PID");
        if (IS("kill")) return issue(cmd,SC1(KILL,n));
        if (IS("sleep")) {
            if (n>21474836) return issue(cmd,-TOOBIG);
            sleep(n*HZ); return 0;
        }
        if (n>1000000) return issue(cmd,-TOOBIG);
        char chunk[2048];
        int pos=0;
        for (int i=1;i<=n;i++) {
            pos+=fmt(chunk+pos,sizeof(chunk)-pos,"%d\n",i);
            if (pos>2000 || i==n) {
                if (writefd(1,chunk,pos)<0) return 1;
                pos=0;
            }
        }
        return 0;
    }
    if (IS("mkdir") || IS("rm") || IS("touch") || IS("stat")) {
        if (!arg) return usage("mkdir DIR | rm PATH | touch FILE | stat FILE");
        if (IS("stat")) return show_stat(arg);
        if (IS("mkdir")) return issue(arg,SC1(MKDIR,arg));
        if (IS("rm")) return issue(arg,SC1(REMOVE,arg));
        Entry e;
        if (SC2(STAT,arg,&e)==0) return 0;
        return issue(arg,save(arg,"",0));
    }
    if (IS("mv") || IS("cp")) {
        if (argc!=3) return usage("mv FROM TO | cp FROM TO");
        if (IS("mv")) return issue(arg,SC2(MOVE,arg,argv[2]));
    }
    buffer=alloc(MAX_FILE+1);
    if (!buffer) return issue(cmd,-NOMEM);
    if (IS("bench")) return bench();
    if (IS("wc") || IS("upper") || IS("lower") || IS("grep") || IS("sort") || IS("head"))
        return filter(cmd,argc,argv);
    if (IS("cat")) {
        if (!arg) {
            int n=collect(0);
            if (n<0) return issue(cmd,n);
            return issue(cmd,writefd(1,buffer,n));
        }
        for (int i=1;i<argc;i++) {
            int n=getfile(argv[i]);
            if (n<0) return issue(argv[i],n);
            if (writefd(1,buffer,n)<0) return 1;
        }
        return 0;
    }
    if (!arg) return usage("write FILE TEXT | append FILE TEXT | crc FILE | hex FILE");
    if (IS("write") || IS("append") || IS(".store") || IS(".append"))
        return write_text(argc,argv,IS("append")||IS(".append"),cmd[0]=='.');
    if (IS("crc") || IS("hex") || IS("cp")) {
        int n=getfile(arg);
        if (n<0) return issue(arg,n);
        if (IS("cp")) return issue(argv[2],save(argv[2],buffer,n));
        if (IS("crc")) { printf("%08x  %s\n",crc32(buffer,n),arg); return 0; }
        for (int i=0;i<n;i+=16) {
            char row[80];
            int j=fmt(row,sizeof(row),"%06x  ",i);
            for (int a=i;a<i+16;a++)
                j+=fmt(row+j,sizeof(row)-j,a<n?"%02x ":"   ",(u8)buffer[a<n?a:0]);
            row[j++]=' ';
            for (int a=i;a<i+16 && a<n;a++) {
                u8 c=buffer[a];
                row[j++]=c>=32 && c<127?c:'.';
            }
            row[j++]='\n';
            writefd(1,row,j);
        }
        return 0;
    }
    print("This command is a shell built-in or requires its own executable.\n");
    return 2;
}
