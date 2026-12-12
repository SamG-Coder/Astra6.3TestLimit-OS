#include "kernel.h"

/*
 * All kernel entries are interrupt gates on one CPU. A blocking call saves
 * its user frame with EIP pointing at the two-byte INT instruction, then
 * retries on wakeup. No thread keeps a suspended kernel stack.
 */
typedef struct {
    int type, pipe;
} Fd;
enum { CLOSED, TERMINAL, READER, WRITER };
typedef struct {
    u8 data[4096];
    u32 head, size, readers, writers;
} Pipe;
typedef struct {
    Frame regs;
    Space space;
    u8 fp[512] __attribute__((aligned(16)));
    Process p;
    int cwd, status;
    u32 wake, waiting_group;
    Fd fd[MAX_FDS];
} Task;
static Task tasks[MAX_TASKS], *current;
static Task *fp_owner;
static bool fxsr;
static Pipe pipes[16];
static u32 foreground[TTYS], shell[TTYS], serial_pid;
static bool interrupted[TTYS];
static int cursor=-1;
volatile u32 ticks;

/* The kernel itself is built for integer registers only. On machines with
   FXSR and SSE, preserve the complete legacy floating point and SIMD state
   on a process switch, including across an idle interval. */
static void init_fp(void) {
    u32 a,b,c,d,cr0,cr4;
    __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1));
    fxsr=(d&0x03000000)==0x03000000;
    __asm__ volatile("mov %%cr0,%0":"=r"(cr0));
    cr0=fxsr?((cr0&~12u)|0x22u):(cr0|4u);
    __asm__ volatile("mov %0,%%cr0"::"r"(cr0));
    if (fxsr) {
        __asm__ volatile("mov %%cr4,%0":"=r"(cr4));
        cr4|=0x600;
        __asm__ volatile("mov %0,%%cr4"::"r"(cr4));
    }
}
static void switch_fp(Task *next) {
    if (!fxsr || fp_owner==next) return;
    if (fp_owner) __asm__ volatile("fxsave %0":"=m"(fp_owner->fp));
    __asm__ volatile("fxrstor %0"::"m"(next->fp));
    fp_owner=next;
}

static int spawn(const char *path, char **argv, int in, int out, int group, int tty);
static bool live(Task *t) { return t->p.state && t->p.state!=ZOMBIE; }
static Task *find(u32 pid) {
    for (Task *t=tasks;t<tasks+MAX_TASKS;t++) if (t->p.state && t->p.pid==pid) return t;
    return NULL;
}
bool cwd_busy(int id) {
    for (Task *t=tasks;t<tasks+MAX_TASKS;t++) if (live(t) && t->cwd==id) return true;
    return false;
}
static void wake(int state) {
    for (Task *t=tasks;t<tasks+MAX_TASKS;t++) if ((int)t->p.state==state) t->p.state=READY;
}
static int block(int state) {
    current->regs.eip-=2;
    current->p.state=state;
    return current->regs.eax;
}
static void retain(Fd f) {
    if (f.type==READER) pipes[f.pipe].readers++;
    if (f.type==WRITER) pipes[f.pipe].writers++;
}
static void drop(Fd *f) {
    if (f->type==READER) { pipes[f->pipe].readers--; wake(WRITING); }
    if (f->type==WRITER) { pipes[f->pipe].writers--; wake(READING); }
    f->type=CLOSED;
}
static int pipe_create(int *pair) {
    int r=-1,w=-1;
    for (int i=2;i<MAX_FDS;i++) if (!current->fd[i].type) {
        if (r<0) r=i;
        else { w=i; break; }
    }
    if (w<0) return -NOSPACE;
    for (u32 i=0;i<ARRAY_LEN(pipes);i++) {
        Pipe *p=&pipes[i];
        if (p->readers || p->writers) continue;
        p->readers=p->writers=1;
        p->head=p->size=0;
        current->fd[r]=(Fd){READER,i};
        current->fd[w]=(Fd){WRITER,i};
        pair[0]=r; pair[1]=w;
        return 0;
    }
    return -NOSPACE;
}

static int stream(u32 fd, u8 *buf, u32 len, bool write, bool poll) {
    if (fd>=MAX_FDS) return -INVALID;
    if (!len) return 0;
    if (len>4096) len=4096;
    if (!user_ok(&current->space,(u32)buf,len,!write)) return -INVALID;
    Fd f=current->fd[fd];
    int tty=current->p.tty;
    if (f.type==TERMINAL) {
        if (write) { tty_write(tty,(char *)buf,len); return len; }
        if (foreground[tty]!=current->p.group) return -DENIED;
        int n=tty_read(tty,buf,len);
        return n?n:(poll?-AGAIN:block(INPUT));
    }
    if (f.type!=(write?WRITER:READER)) return -INVALID;
    Pipe *p=&pipes[f.pipe];
    u32 cap=sizeof(p->data);
    if (write) {
        if (!p->readers) return -BROKEN;
        if (p->size==cap) return block(WRITING);
        if (len>cap-p->size) len=cap-p->size;
        for (u32 i=0;i<len;i++) p->data[(p->head+p->size+i)%cap]=buf[i];
        p->size+=len;
        wake(READING);
    } else {
        if (!p->size && p->writers) return poll?-AGAIN:block(READING);
        if (len>p->size) len=p->size;
        for (u32 i=0;i<len;i++) buf[i]=p->data[(p->head+i)%cap];
        p->head=(p->head+len)%cap;
        p->size-=len;
        wake(WRITING);
    }
    return len;
}

static void finish(Task *t, int status) {
    if (!live(t)) return;
    if (t==fp_owner) fp_owner=NULL;
    if (t==current) activate(NULL);
    if (foreground[t->p.tty]==t->p.group) end_blit(t->p.tty);
    for (int i=0;i<MAX_FDS;i++) drop(&t->fd[i]);
    vm_destroy(&t->space);
    t->p.pages=0;
    t->status=status;
    t->p.state=t->p.parent?ZOMBIE:UNUSED;
    if (shell[t->p.tty]==t->p.pid) shell[t->p.tty]=0;
    for (Task *c=tasks;c<tasks+MAX_TASKS;c++) if (c->p.parent==t->p.pid) {
        c->p.parent=0;
        if (c->p.state==ZOMBIE) c->p.state=UNUSED;
    }
    wake(WAIT);
}

static int wait_for(int pid, int *status, int nonblocking) {
    bool found=false;
    for (Task *t=tasks;t<tasks+MAX_TASKS;t++) {
        if (!t->p.state || t->p.parent!=current->p.pid || (pid && t->p.pid!=(u32)pid)) continue;
        if (t->p.state==ZOMBIE) {
            *status=t->status;
            t->p.state=UNUSED;
            return t->p.pid;
        }
        found=true;
    }
    if (!found) return -NOCHILD;
    return nonblocking?0:block(WAIT);
}

static const char *string(u32 addr) {
    for (u32 i=0;i<MAX_PATH;i++) {
        if (!user_ok(&current->space,addr+i,1,false)) return NULL;
        if (!*(char *)(addr+i)) return (const char *)addr;
    }
    return NULL;
}

static int spawn(const char *path, char **argv, int in, int out, int group, int tty) {
    Task *t=tasks;
    while (t<tasks+MAX_TASKS && t->p.state) t++;
    if (t==tasks+MAX_TASKS) return -BUSY;
    char args[MAX_ARGS][MAX_PATH];
    int argc=0;
    for (;argc<=MAX_ARGS;argc++) {
        if (current && !user_ok(&current->space,(u32)&argv[argc],4,false)) return -INVALID;
        if (!argv[argc]) break;
        if (argc==MAX_ARGS || (current && !string((u32)argv[argc]))) return -TOOBIG;
        copystr(args[argc],argv[argc],MAX_PATH);
    }
    if (!argc) return -INVALID;
    memset(t,0,sizeof(*t));
    t->fp[0]=0x7f; t->fp[1]=3;        /* x87 control word 0x037f */
    t->fp[24]=0x80; t->fp[25]=0x1f;   /* MXCSR 0x1f80 */
    if (current) {
        if ((u32)in>=MAX_FDS || (u32)out>=MAX_FDS ||
            !current->fd[in].type || !current->fd[out].type ||
            current->fd[in].type==WRITER || current->fd[out].type==READER) return -INVALID;
        t->cwd=current->cwd;
        t->p.parent=current->p.pid;
        t->fd[0]=current->fd[in];
        t->fd[1]=current->fd[out];
        if (group>0 && ((u32)group!=current->waiting_group || (u32)group!=foreground[tty]))
            return -DENIED;
        if (!group && current->p.group!=foreground[tty]) group=-1;
    } else {
        int home=fs_dir(ROOT,"/home");
        t->cwd=home<0?ROOT:home;
        t->fd[0].type=t->fd[1].type=TERMINAL;
    }
    const void *image;
    int size=fs_image(t->cwd,path,&image);
    if (size<0) return size;
    int r=elf_load(&t->space,image,size);
    if (r<0) { vm_destroy(&t->space); return r; }
    retain(t->fd[0]); retain(t->fd[1]);
    copystr(t->p.name,args[0],sizeof(t->p.name));
    t->p.state=READY;
    t->p.pid=++serial_pid;
    t->p.tty=tty;
    t->p.group=group>0?(u32)group:t->p.pid;
    if (group==0) {
        foreground[tty]=t->p.pid;
        if (current) current->waiting_group=t->p.pid;
    }

    /* The new image has the same virtual addresses as its parent. Do not
       dereference any parent pointers until we restore the original CR3. */
    activate(&t->space);
    u32 sp=TOP, strings[MAX_ARGS];
    for (int i=argc-1;i>=0;i--) {
        u32 n=strlen(args[i])+1;
        sp-=n;
        memcpy((void *)sp,args[i],n);
        strings[i]=sp;
    }
    sp=(sp-(argc+2)*4)&~15u;
    u32 *stack=(u32 *)sp;
    stack[0]=argc;
    for (int i=0;i<argc;i++) stack[i+1]=strings[i];
    stack[argc+1]=0;
    activate(current?&current->space:NULL);
    t->regs=(Frame){.eip=t->space.entry,.cs=27,.ss=35,.flags=0x202,.useresp=sp};
    return t->p.pid;
}

#define CHECK(addr,len,w) do { if (!user_ok(&current->space,(addr),(len),(w))) return -INVALID; } while (0)
static int syscall(Frame *f) {
    u32 a=f->ebx,b=f->ecx,c=f->edx,d=f->esi,e=f->edi;
    int cwd=current->cwd, tty=current->p.tty;
    const char *path=NULL;
    if ((f->eax>=SYS_LIST && f->eax<=SYS_MOVE) || f->eax==SYS_CHDIR || f->eax==SYS_SPAWN) {
        path=string(a);
        if (!path) return -INVALID;
    }
    switch (f->eax) {
    case SYS_EXIT: finish(current,a); return 0;
    case SYS_POLL:
    case SYS_READ:
    case SYS_WRITE: return stream(a,(u8 *)b,c,f->eax==SYS_WRITE,f->eax==SYS_POLL);
    case SYS_PIPE: CHECK(a,8,true); return pipe_create((int *)a);
    case SYS_CLOSE:
        if (a>=MAX_FDS || !current->fd[a].type) return -INVALID;
        drop(&current->fd[a]); return 0;
    case SYS_SPAWN: return spawn(path,(char **)b,c,d,e,tty);
    case SYS_WAIT: CHECK(b,4,true); return wait_for(a,(int *)b,c);
    case SYS_FOCUS:
        if (current->p.pid!=shell[tty] && current->p.group!=foreground[tty] &&
            current->waiting_group!=foreground[tty]) return -DENIED;
        current->waiting_group=0;
        foreground[tty]=current->p.group; return 0;
    case SYS_SLEEP:
        if (a>0x7fffffff) return -INVALID;
        current->wake=ticks+a;
        current->p.state=SLEEP;
        return 0;
    case SYS_KILL: {
        Task *victim=find(a);
        if (!victim || !live(victim)) return -NOENT;
        if (victim->p.pid==shell[victim->p.tty]) return -DENIED;
        finish(victim,137);
        return 0;
    }
    case SYS_PID: return current->p.pid;
    case SYS_TICKS: return ticks;
    case SYS_ALLOC: return vm_alloc(&current->space,a);
    case SYS_TASK:
        CHECK(b,sizeof(Process),true);
        if (a>=MAX_TASKS || !tasks[a].p.state) return -NOENT;
        tasks[a].p.pages=tasks[a].space.pages;
        *(Process *)b=tasks[a].p; return 0;
    case SYS_INFO: {
        CHECK(a,sizeof(Info),true);
        Info info;
        vm_info(&info); fs_info(&info);
        info.graphics=graphics_on();
        *(Info *)a=info;
        return 0;
    }
    case SYS_CHDIR: {
        int id=fs_dir(cwd,path);
        if (id<0) return id;
        current->cwd=id; return 0;
    }
    case SYS_PWD: CHECK(a,MAX_PATH,true); return fs_pwd(cwd,(char *)a);
    case SYS_LIST: CHECK(c,sizeof(Entry),true); return fs_list(cwd,path,b,(Entry *)c);
    case SYS_STAT: CHECK(b,sizeof(Entry),true); return fs_stat(cwd,path,(Entry *)b);
    case SYS_LOAD:
        CHECK(b,c,true); return fs_load(cwd,path,(void *)b,c);
    case SYS_SAVE:
        CHECK(b,c,false); return fs_save(cwd,path,(void *)b,c);
    case SYS_MKDIR: return fs_mkdir(cwd,path);
    case SYS_REMOVE: return fs_remove(cwd,path);
    case SYS_MOVE: {
        const char *to=string(b);
        if (!to) return -INVALID;
        return fs_move(cwd,path,to);
    }
    case SYS_CLOCK: CHECK(a,sizeof(Clock),true); rtc((Clock *)a); return 0;
    case SYS_POWER: power(a); return 0;
    case SYS_MOUSE: CHECK(a,sizeof(Mouse),true); mouse_state(tty,(Mouse *)a); return 0;
    case SYS_CHECK: return fs_check();
    case SYS_NET: CHECK(a,sizeof(Link),true); return net_info((Link *)a);
    case SYS_SEND: CHECK(a,sizeof(Datagram),false); return net_send((const Datagram *)a);
    case SYS_RECEIVE:
        CHECK(b,sizeof(Datagram),true);
        if (a>65535 || !a) return -INVALID;
        return net_receive(a,(Datagram *)b);
    case SYS_TTY: return a<MAX_FDS && current->fd[a].type==TERMINAL?tty+1:0;
    case SYS_FONT: CHECK(a,4096,true); memcpy((void *)a,(const void *)0x6000,4096); return 0;
    case SYS_BLIT:
        if (current->p.group!=foreground[tty]) return -DENIED;
        if (!a) { end_blit(tty); return 0; }
        CHECK(a,CANVAS_W*CANVAS_H,false);
        CHECK(b,256*sizeof(u32),false);
        return blit(tty,(const u8 *)a,(const u32 *)b);
    default: return -INVALID;
    }
}
#undef CHECK

bool interrupt_group(int tty) {
    if (foreground[tty]==shell[tty]) return false;
    interrupted[tty]=true;
    return true;
}

static void ensure_shell(int tty) {
    if (shell[tty]) return;
    char *argv[]={"sh",NULL,NULL,NULL};
    static bool launched[TTYS];
    if (!launched[tty]) {
        if (tty==1) argv[1]="@/bin/files";
        if (tty==2) argv[1]="@/bin/top";
        if (tty==3) { argv[1]="@/bin/edit"; argv[2]="notes.txt"; }
    }
    Task *saved=current;
    current=NULL;
    int pid=spawn("/bin/sh",argv,0,1,0,tty);
    current=saved;
    if (pid<0) {
        if (pid==-BUSY || pid==-NOMEM) {
            for (int i=0;i<TTYS;i++) if (shell[i]) { tty_switch(i); return; }
        }
        panic("Cannot start /bin/sh");
    }
    shell[tty]=pid;
    launched[tty]=true;
}

static Frame *schedule(bool rotate) {
    for (;;) {
        poll_console();
        for (int i=0;i<TTYS;i++) if (interrupted[i]) {
            interrupted[i]=false;
            for (Task *t=tasks;t<tasks+MAX_TASKS;t++)
                if (live(t) && (int)t->p.tty==i && t->p.group==foreground[i] && t->p.pid!=shell[i])
                    finish(t,130);
        }
        ensure_shell(tty_active());
        for (Task *t=tasks;t<tasks+MAX_TASKS;t++) {
            if (t->p.state==SLEEP && (i32)(ticks-t->wake)>=0) t->p.state=READY;
            if (t->p.state==INPUT && tty_ready(t->p.tty)) t->p.state=READY;
        }
        if (!rotate && current && current->p.state==READY) {
            switch_fp(current);
            activate(&current->space);
            return &current->regs;
        }
        for (int j=0;j<MAX_TASKS;j++) {
            cursor=(cursor+1)%MAX_TASKS;
            Task *next=&tasks[cursor];
            if (next->p.state!=READY) continue;
            current=next;
            switch_fp(current);
            activate(&current->space);
            return &current->regs;
        }
        current=NULL;
        activate(NULL);
        idle();
    }
}

Frame *trap(Frame *f) {
    u32 v=f->vector;
    if (v>=32 && v<48) {
        if (v==32) {
            ticks++;
            net_poll();
            if (current) current->p.ticks++;
        } else if (v==33 || v==44) {
            u8 status=inb(0x64);
            if (status&1) {
                u8 b=inb(0x60);
                if (status&32) mouse_irq(b);
                else key_irq(b);
            }
        }
        if (v>=40) outb(0xa0,0x20);
        outb(0x20,0x20);
        if (!(f->cs&3)) return f; /* Nested hardware IRQ during idle. */
    } else if (!(f->cs&3)) {
        u32 cr2;
        __asm__ volatile("mov %%cr2,%0":"=r"(cr2));
        logmsg("kernel trap %u eip=%x code=%x cr2=%x\n",v,f->eip,f->code,cr2);
        panic("Kernel exception");
    }
    current->regs=*f;
    if (v==128) {
        int result=syscall(&current->regs);
        current->regs.eax=result;
    } else if (v<32 || v>=48) {
        char msg[128];
        int n=fmt(msg,sizeof(msg),"\n[pid %u %s] exception %u at %08x\n",
                  current->p.pid,current->p.name,v,f->eip);
        tty_write(current->p.tty,msg,n);
        finish(current,128+v);
    }
    return schedule(v==32);
}

void start_tasks(void) { init_fp(); run_frame(schedule(true)); }
