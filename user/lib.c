#include "lib.h"

void quit(int code) {
    SC1(EXIT,code);
    __builtin_unreachable();
}
int writefd(int fd,const void *data,int n) {
    int done=0;
    while (done<n) {
        int w=SC3(WRITE,fd,(const u8 *)data+done,n-done);
        if (w<=0) return w;
        done+=w;
    }
    return done;
}
void print(const char *s) { writefd(1,s,strlen(s)); }
void printf(const char *format,...) {
    char buf[1024];
    va_list a;
    va_start(a,format);
    vfmt(buf,sizeof(buf),format,a);
    va_end(a);
    print(buf);
}
int issue(const char *name,int result) {
    if (result>=0) return 0;
    printf("%s: %s\n",name,error(result));
    return 1;
}
int number(const char *s) {
    int v=0;
    if (!*s) return -1;
    for (;*s;s++) {
        if (*s<'0' || *s>'9' || v>(2147483647-(*s-'0'))/10) return -1;
        v=v*10+*s-'0';
    }
    return v;
}
int execute(char **args) {
    int pid=spawn(args[0],args,0,1,0);
    if (pid<0) return pid;
    int code;
    int r=waitpid(pid,&code,0);
    SC0(FOCUS);
    return r<0?r:code;
}
int read_line(char *s,int cap) {
    int n=0;
    for (;;) {
        int k=key();
        if (k<0 || k==27 || k==3) return -1;
        if (k=='\n') { s[n]=0; return n; }
        if (k==8 && n) { n--; print("\b \b"); }
        if (k>=32 && k<127 && n<cap-1) { s[n++]=k; writefd(1,&s[n-1],1); }
    }
}
