/* Exercise an unmodified boot image through COM1, including a real reboot. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int input,output;
static pid_t vm;
static char logbuf[512*1024];
static size_t end,begin;

static void stop(void) {
    if (vm>0) { kill(vm,SIGKILL); waitpid(vm,NULL,0); }
}
static void fail(const char *msg) {
    fprintf(stderr,"Guest test failed waiting for [%s]. Serial transcript follows.\n%s\n",msg,logbuf);
    exit(1);
}
static void expect(const char *s) {
    time_t deadline=time(NULL)+10;
    for (;;) {
        char *match=strstr(logbuf+begin,s);
        if (match) { begin=match-logbuf+strlen(s); return; }
        struct pollfd fd={output,POLLIN,0};
        if (time(NULL)>deadline || poll(&fd,1,4000)<=0) fail(s);
        ssize_t n=read(output,logbuf+end,sizeof(logbuf)-end-1);
        if (n<=0) fail(s);
        end+=n;
        if (strstr(logbuf,"PANIC") || strstr(logbuf,"FAIL")) fail("no kernel or test failure");
    }
}
static void send_text(const char *s) {
    if (write(input,s,strlen(s))!=(ssize_t)strlen(s)) fail("write");
}
static void command(const char *s,const char *result) {
    send_text(s);
    send_text("\n");
    expect("\r\n");
    if (result) expect(result);
    expect(" $ ");
}
static void delay(void) {
    struct timespec t={0,130000000};
    nanosleep(&t,NULL);
}
int main(int argc,char **argv) {
    if (argc!=5) return 2;
    int to[2],from[2];
    if (pipe(to) || pipe(from)) return 2;
    char drive[1024];
    snprintf(drive,sizeof(drive),"file=%s,format=raw,if=ide,index=0",argv[2]);
    vm=fork();
    if (vm<0) return 2;
    if (!vm) {
        dup2(to[0],0); dup2(from[1],1);
        close(to[0]); close(to[1]); close(from[0]); close(from[1]);
        execlp(argv[1],argv[1],"-machine","pc","-cpu","pentium3","-nic","none",
               "-m",argv[3],"-display","none","-vga","std","-drive",drive,
               "-serial","stdio","-monitor","none","-boot","c",(char *)NULL);
        perror(argv[1]); _exit(127);
    }
    atexit(stop);
    signal(SIGPIPE,SIG_IGN);
    close(to[0]); close(from[1]);
    input=to[1]; output=from[0];
    expect(argv[4]);
    expect(" $ ");
    command("selftest","All tests passed.");
    send_text("sleep 30\n");
    expect("sleep 30\r\n");
    delay();
    send_text("\003");
    expect("^C");
    expect(" $ ");
    command("echo resumed","resumed\r\n");
    command("mkdir demo",NULL);
    command("cd demo",NULL);
    command("echo 'alpha beta' | upper > test",NULL);
    command("echo second >> test",NULL);
    command("cat < test","ALPHA BETA\r\nsecond");
    command("seq 5000 | wc","5000 lines  5000 words  23893 bytes");
    command("seq 20 | sort | head 3","1\r\n10\r\n11\r\n");
    command("echo 'cat test | grep second' > job",NULL);
    command("sh job","second\r\n");
    command("cp test copy",NULL);
    command("mv copy moved",NULL);
    command("rm test",NULL);
    command("rm /bin/sh","access denied");
    command("./moved","invalid program");
    command("sleep 5 &","[started");
    command("ps","sleep");
    command("check","AFS verified");
    send_text("edit draft\n");
    expect("Ctrl+S  Save");
    send_text("edited");
    delay();
    send_text("\023");
    expect("Saved to disk");
    send_text("\021");
    expect(" $ ");
    command("cat draft","edited");
    if (!strcmp(argv[4],"800x600")) {
        send_text("paint art\n");
        expect("Paint is open");
        send_text("s");
        delay();
        send_text("q");
        expect(" $ ");
        command("stat art","230404 bytes");
    }
    send_text("reboot\n");
    expect("Stopping Astra.");
    expect("Astra 0.1 | x86 protected mode");
    expect(" $ ");
    command("cat demo/moved","ALPHA BETA\r\nsecond");
    command("cat demo/draft","edited");
    command("check","AFS verified");
    send_text("\033OQ");
    expect("FILES   /home");
    send_text("\033[B\n");
    expect("EDIT   welcome.txt");
    send_text("\021");
    expect("FILES   /home");
    send_text("\033OR");
    expect("SYSTEM MONITOR");
    send_text("\033OS");
    expect("EDIT   notes.txt");
    send_text("\033OP");
    expect(" $ ");
    send_text("poweroff\n");
    expect("Stopping Astra.");
    int status;
    for (int tries=0;tries<50;tries++) {
        pid_t r=waitpid(vm,&status,WNOHANG);
        if (r==vm) {
            vm=0;
            if (!WIFEXITED(status) || WEXITSTATUS(status)) fail("clean QEMU shutdown");
            printf("PASS  QEMU %s MiB, %s, syscalls, shell, editor, reboot and disk persistence\n",argv[3],argv[4]);
            return 0;
        }
        delay();
    }
    fail("shutdown");
}
