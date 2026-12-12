#include "lib.h"

#define LINE 384
#define HISTORY 16
#define STAGES 8
#define TOKENS 64
static char history[HISTORY][LINE];
static int lines;
static const char *const commands[]={
    "help","cd","pwd","history","clear","exit","wait","poweroff","reboot",
    "ls","cat","echo","mkdir","rm","mv","cp","touch","write","append","stat",
    "ps","kill","sleep","date","uptime","free","df","check","crc","uname",
    "wc","upper","lower","grep","sort","head","seq","bench","hex",
    "files","edit","top","paint","sh","selftest","net",NULL
};
static bool same(const char *a,const char *b) { return !strcmp(a,b); }

static void welcome(void) {
    Info i;
    SC1(INFO,&i);
    print(CLEAR SHOW);
    printf("\n  " TEAL "A S T R A" BRIGHT "    0.1" RESET "     32-bit x86   /   %s\n",
           i.graphics?"800 x 600":"VGA text");
    printf("  %u KiB free memory    %u KiB free disk    %u files and directories\n\n",
           i.free*4,i.available/2,i.files);
    print("  " TEAL "help" RESET "               Show commands and keyboard shortcuts\n"
          "  " TEAL "cat welcome.txt" RESET "    Read the quick start\n"
          "  " TEAL "selftest" RESET "           Test processes, memory, pipes and storage\n\n");
}

static void help(void) {
    print(TEAL "Astra shell\n" RESET
        "  Files      ls [dir]   cd [dir]  pwd   cat FILE   stat FILE   hex FILE\n"
        "             mkdir DIR  rm PATH   mv OLD NEW       cp FROM TO  touch FILE\n"
        "             write FILE TEXT      append FILE TEXT             crc FILE\n"
        "  Streams    echo  upper  lower  wc  grep TEXT  sort  head N  seq N\n"
        "  System     ps  kill PID  wait  sleep SECONDS  uptime  date  uname\n"
        "             free  df  check  bench  selftest  reboot  poweroff\n"
        "  Apps       files [dir]   edit FILE   top   paint [file]   sh SCRIPT\n"
        "  Network    net   net send IP PORT MESSAGE   net recv PORT\n"
        "  Shell      help  history  clear  exit   ./program [args]   # comment\n\n"
        "  " TEAL "echo 'hello world' | upper > greeting" RESET "     Write a pipeline to disk\n"
        "  " TEAL "cat < greeting >> log" RESET "                     Append to a file\n"
        "  " TEAL "sleep 10 &" RESET "                                Run in the background\n\n"
        "  Up/Down history   Tab complete   Ctrl+C stop   Ctrl+L clear\n"
        "  F1-F4 switch workspaces. Ctrl+T cycles them over serial.\n");
}

static void complete(char *s,int *len) {
    int first=*len;
    while (first && s[first-1]!=' ') first--;
    char *prefix=s+first;
    int n=strlen(prefix), hits=0;
    char common[MAX_NAME+1]={0};
    bool dir=false;
    for (int j=0;;j++) {
        Entry e;
        const char *name;
        if (!first) {
            name=commands[j];
            if (!name) break;
        } else {
            if (SC3(LIST,".",j,&e)<0) break;
            name=e.name;
            dir=e.flags&DIR;
        }
        if (strncmp(name,prefix,n)) continue;
        if (!hits++) copystr(common,name,sizeof(common));
        else {
            int k=0;
            while (common[k] && common[k]==name[k]) k++;
            common[k]=0;
        }
    }
    if (!hits || first+(int)strlen(common)+2>=LINE) return;
    *len=first+copystr(prefix,common,LINE-first);
    if (hits==1) s[(*len)++]=dir?'/':' ';
    s[*len]=0;
}
static int command_line(char *line) {
    char path[MAX_PATH], prompt[80], scratch[LINE]={0};
    if (SC1(PWD,path)<0) copystr(path,"?",sizeof(path));
    char *tail=path;
    if (strlen(path)>28) tail+=strlen(path)-28;
    fmt(prompt,sizeof(prompt),TEAL "%s" RESET " $ ",tail);
    int width=75-strlen(tail);
    int start=0,pos=0,n=0,h=lines;
    line[0]=0;
    print(prompt);
    for (;;) {
        int k=key();
        if (k<0 || (k==4 && !n)) return -1;
        if (k=='\n') {
            print("\n");
            if (n && (!lines || !same(history[(lines-1)%HISTORY],line))) {
                copystr(history[lines%HISTORY],line,LINE); lines++;
            }
            return n;
        }
        if (k==3) { print("^C\n"); return 0; }
        if (k==CTRL('l')) print(CLEAR);
        else if (k==UP || k==DOWN) {
            if (h==lines) copystr(scratch,line,LINE);
            if (k==UP && h>0 && h>lines-HISTORY) h--;
            if (k==DOWN && h<lines) h++;
            n=pos=copystr(line,h==lines?scratch:history[h%HISTORY],LINE);
        } else if (k==LEFT && pos) pos--;
        else if (k==RIGHT && pos<n) pos++;
        else if (k==HOME || k==1) pos=0;
        else if (k==END || k==5) pos=n;
        else if (k==CTRL('u')) line[n=pos=0]=0;
        else if (k=='\t' && pos==n) { complete(line,&n); pos=n; }
        else if (k==8 && pos) {
            memmove(line+pos-1,line+pos,n-pos+1); pos--; n--;
        } else if (k==DEL && pos<n) {
            memmove(line+pos,line+pos+1,n-pos); n--;
        } else if (k>=32 && k<127 && n<LINE-1) {
            memmove(line+pos+1,line+pos,n-pos+1);
            line[pos++]=k; n++;
            if (pos==n && n-start<width) { writefd(1,line+pos-1,1); continue; }
        } else continue;
        if (pos<start) start=pos;
        if (pos-start>=width) start=pos-width+1;
        int end=n-start>width?width:n-start;
        printf("\r\033[2K%s",prompt);
        writefd(1,line+start,end);
        if (start+end>pos) printf("\033[%dD",start+end-pos);
    }
}

typedef struct { int count; char *args[MAX_ARGS+1]; } Command;
typedef struct { int kind; char *word; } Token;
enum { WORD, PIPE, IN, OUT, APPEND, BG };

static int tokenize(const char *line,Token *t,char *storage) {
    int n=0;
    while (*line) {
        if (*line==' ' || *line=='\t' || *line=='\r') { line++; continue; }
        if (*line=='#') break;
        if (n==TOKENS) return -TOOBIG;
        if (strchr("|<>&",*line)) {
            char op=*line++;
            int type=op=='|'?PIPE:op=='<'?IN:op=='&'?BG:OUT;
            if (op=='>' && *line=='>') { type=APPEND; line++; }
            t[n++]=(Token){type,NULL};
            continue;
        }
        t[n++]=(Token){WORD,storage};
        char quote=0;
        while (*line) {
            char c=*line;
            if (!quote && strchr(" \t\r|<>&",c)) break;
            line++;
            if (c==quote) { quote=0; continue; }
            if (!quote && (c=='\'' || c=='"')) { quote=c; continue; }
            if (c=='\\' && quote!='\'' && *line) c=*line++;
            *storage++=c;
        }
        if (quote) return -INVALID;
        *storage++=0;
    }
    return n;
}

static int builtin(Command *cmd) {
    char **a=cmd->args;
    if (same(*a,"cd")) return issue(a[1]?a[1]:"/home",SC1(CHDIR,a[1]?a[1]:"/home"));
    if (same(*a,"exit")) quit(0);
    if (same(*a,"clear")) { print(CLEAR); return 0; }
    if (same(*a,"help")) { help(); return 0; }
    if (same(*a,"history")) {
        for (int j=lines>HISTORY?lines-HISTORY:0;j<lines;j++) printf("%d  %s\n",j+1,history[j%HISTORY]);
        return 0;
    }
    if (same(*a,"wait")) {
        int code;
        while (waitpid(0,&code,0)>0) {}
        return 0;
    }
    if (same(*a,"poweroff") || same(*a,"reboot")) {
        print("Disk synced. Stopping Astra.\n");
        SC1(POWER,same(*a,"reboot"));
        return 0;
    }
    return -1;
}
static int launch(Command *cmd,int in,int out,int group) {
    char path[MAX_PATH];
    const char *name=cmd->args[0];
    if (strchr(name,'/')) copystr(path,name,sizeof(path));
    else {
        if (fmt(path,sizeof(path),"/bin/%s",name)>=MAX_PATH) return -TOOBIG;
        Entry e;
        if (SC2(STAT,path,&e)<0) {
            bool found=same(name,".store") || same(name,".append");
            for (int i=0;commands[i];i++) if (same(commands[i],name)) found=true;
            if (!found) return -NOENT;
            copystr(path,"/bin/tools",sizeof(path));
        }
    }
    return spawn(path,cmd->args,in,out,group);
}

static int pipeline(Command *cmd,int count,bool background) {
    int ids[STAGES+2],running=0,input=0,result=0,group=background?-1:0;
    for (int i=0;i<count;i++) {
        int pair[2]={-1,1};
        if (i+1<count) {
            int r=SC1(PIPE,pair);
            if (r<0) { result=issue("pipe",r); break; }
        }
        int pid=launch(&cmd[i],input,pair[1],group);
        if (input) SC1(CLOSE,input);
        if (pair[1]!=1) SC1(CLOSE,pair[1]);
        input=pair[0];
        if (pid<0) { result=issue(cmd[i].args[0],pid); break; }
        ids[running++]=pid;
        if (!group) group=pid;
    }
    if (input>0) SC1(CLOSE,input);
    if (result) {
        for (int i=0;i<running;i++) SC1(KILL,ids[i]);
    } else if (background) {
        printf("[started %d]\n",ids[0]); return 0;
    }
    for (int i=0;i<running;i++) {
        int code=0;
        if (waitpid(ids[i],&code,0)>0 && code) result=code;
    }
    SC0(FOCUS);
    if (result==130) print(RESET SHOW "^C\n");
    return result;
}

static int run(const char *line) {
    char storage[LINE+TOKENS];
    Token t[TOKENS];
    int n=tokenize(line,t,storage);
    if (!n) return 0;
    if (n<0) return issue("syntax",n);
    bool bg=t[n-1].kind==BG;
    if (bg) n--;
    Command stages[STAGES+2]={0};
    int last=1,first=1;
    char *input=NULL,*output=NULL;
    bool append=false;
    for (int i=0;i<n;i++) {
        Command *c=&stages[last];
        switch (t[i].kind) {
        case WORD:
            if (c->count==MAX_ARGS) return issue("arguments",-TOOBIG);
            c->args[c->count++]=t[i].word;
            break;
        case PIPE:
            if (!c->count || output || last==STAGES) goto syntax;
            last++; break;
        case IN: case OUT: case APPEND: {
            int type=t[i].kind;
            if (++i==n || t[i].kind!=WORD) goto syntax;
            if (type==IN) {
                if (input || last!=1) goto syntax;
                input=t[i].word;
            } else {
                if (output) goto syntax;
                output=t[i].word; append=type==APPEND;
            }
            break;
        }
        default: goto syntax;
        }
    }
    if (!stages[last].count) goto syntax;
    if (!bg && !input && !output && last==1) {
        int r=builtin(&stages[1]);
        if (r>=0) return r;
    }
    if (input) stages[first=0]=(Command){2,{"cat",input}};
    if (output) stages[++last]=(Command){2,{append?".append":".store",output}};
    return pipeline(stages+first,last-first+1,bg);
syntax:
    print("syntax error\n"); return 2;
}

int main(int argc,char **argv) {
    char line[LINE];
    if (argc>=3 && same(argv[1],"-c")) return run(argv[2]);
    bool login=SC1(TTY,0)>0 && SC1(TTY,1)>0;
    if (argc>1 && argv[1][0]=='@') {
        argv[1]++;
        int r=spawn(argv[1],argv+1,0,1,0);
        if (r>=0) { int code; waitpid(r,&code,0); SC0(FOCUS); }
        else issue(argv[1],r);
        argc=1;
    }
    if (argc>1) {
        char *text=alloc(MAX_FILE+1);
        if (!text) return issue("script",-NOMEM);
        int size=load(argv[1],text,MAX_FILE);
        if (size<0) return issue(argv[1],size);
        text[size]=0;
        int r=0;
        for (char *p=text;*p;) {
            char *next=strchr(p,'\n');
            if (next) *next++=0;
            if (strlen(p)>=LINE) return issue("script line",-TOOBIG);
            r=run(p);
            if (!next) break;
            p=next;
        }
        return r;
    }
    if (login) welcome();
    for (;;) {
        int status;
        while (waitpid(0,&status,1)>0) {}
        if (login) {
            if (command_line(line)<0) return 0;
        } else {
            int n=0,k;
            while ((k=key())>=0 && k!='\n') {
                if (n>=LINE-1) return issue("line",-TOOBIG);
                line[n++]=k;
            }
            if (!n && k<0) return 0;
            line[n]=0;
        }
        run(line);
    }
}
