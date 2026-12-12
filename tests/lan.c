/* A private socketpair is the entire Ethernet link. No host network access. */
#define _POSIX_C_SOURCE 200809L
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef struct { pid_t pid; int fd; char log[32768]; size_t used,pos; } Guest;
static Guest a,b;
static void shutdown_guest(Guest *g) {
    int status;
    for (int i=0;i<50;i++) {
        if (waitpid(g->pid,&status,WNOHANG)==g->pid) {
            g->pid=0;
            if (!WIFEXITED(status) || WEXITSTATUS(status)) exit(1);
            return;
        }
        struct timespec t={0,50000000};
        nanosleep(&t,NULL);
    }
    exit(1);
}
static void cleanup(void) {
    if (a.pid>0) { kill(a.pid,SIGTERM); waitpid(a.pid,NULL,0); }
    if (b.pid>0) { kill(b.pid,SIGTERM); waitpid(b.pid,NULL,0); }
}
static void failed(const char *why) {
    fprintf(stderr,"LAN test: %s\nFirst console:\n%s\nSecond console:\n%s\n",why,a.log,b.log);
    exit(1);
}
static void boot(Guest *g,char **argv,int id,int wire,int other) {
    int serial[2];
    if (socketpair(AF_UNIX,SOCK_STREAM,0,serial)) failed("console");
    g->pid=fork();
    if (g->pid<0) failed("fork");
    if (!g->pid) {
        char drive[1024],nic[128],net[64];
        close(other);
        close(serial[0]);
        dup2(serial[1],0);
        dup2(serial[1],1);
        close(serial[1]);
        snprintf(drive,sizeof(drive),"file=%s,format=raw,if=ide",argv[2]);
        snprintf(nic,sizeof(nic),"rtl8139,netdev=lan,mac=52:54:00:12:34:%02x,romfile=",id);
        snprintf(net,sizeof(net),"socket,id=lan,fd=%d",wire);
        execlp(argv[1],argv[1],"-display","none","-m","8","-snapshot",
               "-serial","stdio","-monitor","none","-drive",drive,
               "-netdev",net,"-device",nic,(char *)NULL);
        perror(argv[1]); _exit(127);
    }
    close(serial[1]);
    g->fd=serial[0];
}
static void expect(Guest *g,const char *s) {
    time_t deadline=time(NULL)+10;
    for (;;) {
        char *p=strstr(g->log+g->pos,s);
        if (p) { g->pos=p-g->log+strlen(s); return; }
        struct pollfd f={g->fd,POLLIN,0};
        if (time(NULL)>deadline || poll(&f,1,3500)<=0) failed(s);
        ssize_t n=read(g->fd,g->log+g->used,sizeof(g->log)-g->used-1);
        if (n<=0) failed(s);
        g->used+=n;
    }
}
static void command(Guest *g,const char *s) {
    if (write(g->fd,s,strlen(s))!=(ssize_t)strlen(s)) failed("send");
}
int main(int argc,char **argv) {
    if (argc!=3) return 2;
    int lan[2];
    if (socketpair(AF_UNIX,SOCK_STREAM,0,lan)) return 2;
    atexit(cleanup);
    signal(SIGPIPE,SIG_IGN);
    boot(&a,argv,1,lan[0],lan[1]);
    boot(&b,argv,2,lan[1],lan[0]);
    close(lan[0]); close(lan[1]);
    expect(&a,"10.0.0.1/24");
    expect(&b,"10.0.0.2/24");
    expect(&a," $ ");
    expect(&b," $ ");
    command(&b,"net recv 7070\n");
    command(&a,"net send 10.0.0.2 7070 first\n");
    expect(&a," $ ");
    expect(&b,"10.0.0.1  first");
    expect(&b," $ ");
    command(&a,"net recv 7071\n");
    command(&b,"net send 10.0.0.1 7071 return\n");
    expect(&b," $ ");
    expect(&a,"10.0.0.2  return");
    expect(&a," $ ");
    command(&a,"poweroff\n");
    command(&b,"poweroff\n");
    expect(&a,"Stopping Astra.");
    expect(&b,"Stopping Astra.");
    shutdown_guest(&a);
    shutdown_guest(&b);
    puts("PASS  two isolated QEMU guests exchanged UDP messages in both directions");
}
