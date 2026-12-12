#include "fs.h"

/* Two alternating snapshots. Only the image builder has a format operation. */
#define MAGIC 0x31534641u
#define USED 4
#define SECTORS(n) (((n)+511)/512)

typedef struct {
    Entry item;
    u32 parent, lba, checksum, reserved;
} Node;
typedef struct {
    u32 magic, generation, crc, sectors;
    u8 reserved[48];
    Node nodes[NODE_COUNT];
} Snapshot;
_Static_assert(sizeof(Snapshot)==SLOT_SIZE*512, "bad volume layout");
static Snapshot slots[2];
static int active;
static bool readonly;
static u8 used[DISK_SECTORS];
static u8 block[512], scratch[MAX_FILE] __attribute__((aligned(4)));
#define LIVE (slots[active].nodes)
#define PENDING (slots[active^1].nodes)

static bool valid_name(const char *s) {
    if (!*s || !strcmp(s,".") || !strcmp(s,"..")) return false;
    for (;*s;s++) if (*s<' ' || *s>126 || *s=='/') return false;
    return true;
}

static bool valid(Snapshot *s) {
    u32 saved=s->crc;
    s->crc=0;
    u32 result=crc32(s,sizeof(*s));
    s->crc=saved;
    Node *v=s->nodes;
    if (s->magic!=MAGIC || s->sectors!=DISK_SECTORS || result!=saved ||
        v[0].item.flags!=(DIR|USED) || v[0].parent!=ROOT) return false;
    memset(used,0,sizeof(used));
    for (u32 i=1;i<NODE_COUNT;i++) {
        Node *n=&v[i];
        if (!(n->item.flags&USED)) continue;
        if (n->item.name[MAX_NAME] || !valid_name(n->item.name)) return false;
        for (u32 j=1;j<i;j++) {
            if ((v[j].item.flags&USED) && n->parent==v[j].parent &&
                !strcmp(v[j].item.name,n->item.name)) return false;
        }
        for (u32 p=n->parent,k=0;p;p=v[p].parent) {
            if (p>=NODE_COUNT || ++k>=NODE_COUNT ||
                (v[p].item.flags&(USED|DIR))!=(USED|DIR)) return false;
        }
        if (n->item.size>MAX_FILE || ((n->item.flags&DIR) && n->item.size)) return false;
        u32 sectors=SECTORS(n->item.size);
        if (sectors && (n->lba<DATA_START || n->lba>DISK_SECTORS-sectors)) return false;
        for (u32 j=0;j<sectors;j++) if (used[n->lba+j]++) return false;
    }
    return true;
}

int fs_mount(void) {
    bool ok[2];
    for (int i=0;i<2;i++)
        ok[i]=!disk_read(FS_START+i*SLOT_SIZE,SLOT_SIZE,&slots[i]) && valid(&slots[i]);
    if (!ok[0] && !ok[1]) return -CORRUPT;
    active=ok[1] && (!ok[0] || (i32)(slots[1].generation-slots[0].generation)>0);
    readonly=false;
    return 0;
}

static void begin(void) { slots[active^1]=slots[active]; }
static int commit(void) {
    if (readonly) return -IO;
    Snapshot *s=&slots[active^1];
    s->generation++;
    s->crc=0;
    s->crc=crc32(s,sizeof(*s));
    if (disk_write(FS_START+(active^1)*SLOT_SIZE,SLOT_SIZE,s)<0 || disk_flush()<0) {
        /* A failed barrier leaves the generation on disk uncertain. */
        readonly=true;
        return -IO;
    }
    active^=1;
    return 0;
}

static int lookup(int dir, const char *name) {
    for (u32 i=1;i<NODE_COUNT;i++) {
        Node *n=&LIVE[i];
        if ((n->item.flags&USED) && n->parent==(u32)dir && !strcmp(n->item.name,name)) return i;
    }
    return -NOENT;
}

/* With leaf supplied, resolve the parent and return the final component separately. */
static int walk(int cwd, const char *path, char *leaf) {
    if (!path || !*path || strlen(path)>=MAX_PATH) return -INVALID;
    if (*path=='/') cwd=ROOT;
    for (;;) {
        if (!(LIVE[cwd].item.flags&DIR)) return -NOTDIR;
        while (*path=='/') path++;
        if (!*path) return leaf?-INVALID:cwd;
        char name[MAX_NAME+1];
        int n=0;
        while (*path && *path!='/') {
            if (n==MAX_NAME) return -TOOBIG;
            name[n++]=*path++;
        }
        name[n]=0;
        if (!*path && leaf) {
            if (!valid_name(name)) return -INVALID;
            copystr(leaf,name,MAX_NAME+1);
            return cwd;
        }
        if (!strcmp(name,"..")) cwd=LIVE[cwd].parent;
        else if (strcmp(name,".")) {
            cwd=lookup(cwd,name);
            if (cwd<0) return cwd;
        }
        if (!*path) return cwd;
    }
}

int fs_dir(int cwd, const char *path) {
    int id=walk(cwd,path,NULL);
    if (id<0) return id;
    return (LIVE[id].item.flags&DIR)?id:-NOTDIR;
}

int fs_pwd(int cwd, char *buf) {
    int p=MAX_PATH-1;
    buf[p]=0;
    if (!cwd) buf[--p]='/';
    for (;cwd;cwd=LIVE[cwd].parent) {
        const char *s=LIVE[cwd].item.name;
        int len=strlen(s);
        if (p<=len) return -TOOBIG;
        p-=len;
        memcpy(buf+p,s,len);
        buf[--p]='/';
    }
    memmove(buf,buf+p,MAX_PATH-p);
    return 0;
}

static int entry(int i, Entry *out) {
    if (i<0) return i;
    *out=LIVE[i].item;
    out->flags&=~USED;
    return 0;
}
int fs_stat(int cwd, const char *path, Entry *out) { return entry(walk(cwd,path,NULL),out); }
int fs_list(int cwd, const char *path, u32 index, Entry *out) {
    int id=fs_dir(cwd,path);
    if (id<0) return id;
    for (u32 i=1;i<NODE_COUNT;i++)
        if ((LIVE[i].item.flags&USED) && LIVE[i].parent==(u32)id && !index--)
            return entry(i,out);
    return -NOENT;
}

static int load_node(Node *n, u8 *buf, u32 cap) {
    if (n->item.flags&DIR) return -ISDIR;
    u32 len=n->item.size, full=len/512, rest=len%512;
    if (len>cap) return -TOOBIG;
    if (full && disk_read(n->lba,full,buf)<0) return -IO;
    if (rest) {
        if (disk_read(n->lba+full,1,block)<0) return -IO;
        memcpy(buf+full*512,block,rest);
    }
    return crc32(buf,len)==n->checksum?(int)len:-CORRUPT;
}
int fs_load(int cwd, const char *path, void *buf, u32 cap) {
    int id=walk(cwd,path,NULL);
    return id<0?id:load_node(&LIVE[id],buf,cap);
}
/* Kernel calls run to completion. Reuse the checksum buffer for the ELF
   loader, which consumes the returned bytes before the next disk call. */
int fs_image(int cwd, const char *path, const void **data) {
    *data=scratch;
    return fs_load(cwd,path,scratch,sizeof(scratch));
}
int fs_check(void) {
    if (!valid(&slots[active])) return -CORRUPT;
    int count=0;
    for (u32 i=1;i<NODE_COUNT;i++) {
        if ((LIVE[i].item.flags&(USED|DIR))!=USED) continue;
        int r=load_node(&LIVE[i],scratch,sizeof(scratch));
        if (r<0) return r;
        count++;
    }
    return count;
}

static int extent(u32 size) {
    if (!size) return 0;
    memset(used,0,sizeof(used));
    for (u32 i=1;i<NODE_COUNT;i++) {
        Node *n=&LIVE[i];
        if ((n->item.flags&USED) && n->item.size) memset(used+n->lba,1,SECTORS(n->item.size));
    }
    u32 length=0;
    for (u32 i=DATA_START;i<DISK_SECTORS;i++) {
        length=used[i]?0:length+1;
        if (length==size) return i+1-size;
    }
    return -NOSPACE;
}
static u32 prefix_length(int parent) {
    u32 len=0;
    for (int i=parent;i;i=LIVE[i].parent) len+=1+strlen(LIVE[i].item.name);
    return len;
}

static int create(int cwd, const char *path, const u8 *buf, u32 len, bool dir) {
    if (readonly) return -IO;
    if (len>MAX_FILE) return -TOOBIG;
    char name[MAX_NAME+1];
    int parent=walk(cwd,path,name);
    if (parent<0) return parent;
    if (prefix_length(parent)+1+strlen(name)>=MAX_PATH) return -TOOBIG;
    if (LIVE[parent].item.flags&LOCKED) return -DENIED;
    int i=lookup(parent,name);
    if (i>=0) {
        if (LIVE[i].item.flags&LOCKED) return -DENIED;
        if (dir) return -EXISTS;
        if (LIVE[i].item.flags&DIR) return -ISDIR;
    } else {
        for (i=1;i<(int)NODE_COUNT && (LIVE[i].item.flags&USED);i++) {}
        if (i==(int)NODE_COUNT) return -NOSPACE;
    }
    int lba=extent(SECTORS(len));
    if (lba<0) return lba;
    begin();
    Node *n=&PENDING[i];
    memset(n,0,sizeof(*n));
    n->parent=parent;
    copystr(n->item.name,name,sizeof(n->item.name));
    n->item.flags=USED|(dir?DIR:0);
    n->item.size=len;
    n->lba=lba;
    n->checksum=crc32(buf,len);
    u32 full=len/512, rest=len%512;
    if (full && disk_write(lba,full,buf)<0) return -IO;
    if (rest) {
        memset(block,0,512);
        memcpy(block,buf+full*512,rest);
        if (disk_write(lba+full,1,block)<0) return -IO;
    }
    if (len && disk_flush()<0) return -IO;
    return commit();
}
int fs_save(int cwd, const char *path, const void *buf, u32 len) {
    return create(cwd,path,buf,len,false);
}
int fs_mkdir(int cwd, const char *path) { return create(cwd,path,NULL,0,true); }

static int source(int cwd, const char *path) {
    char name[MAX_NAME+1];
    int p=walk(cwd,path,name);
    if (p<0) return p;
    int i=lookup(p,name);
    if (i<0) return i;
    if ((LIVE[p].item.flags|LIVE[i].item.flags)&LOCKED) return -DENIED;
    return i;
}
int fs_remove(int cwd, const char *path) {
    int id=source(cwd,path);
    if (id<0) return id;
    if (cwd_busy(id)) return -BUSY;
    for (u32 i=1;i<NODE_COUNT;i++)
        if ((LIVE[i].item.flags&USED) && LIVE[i].parent==(u32)id) return -NOTEMPTY;
    begin();
    memset(&PENDING[id],0,sizeof(Node));
    return commit();
}
int fs_move(int cwd, const char *from, const char *to) {
    int id=source(cwd,from);
    if (id<0) return id;
    char name[MAX_NAME+1];
    int p=walk(cwd,to,name);
    if (p<0) return p;
    if (LIVE[p].item.flags&LOCKED) return -DENIED;
    if (lookup(p,name)>=0) return -EXISTS;
    for (int j=p;j;j=LIVE[j].parent) if (j==id) return -INVALID;
    u32 new_length=prefix_length(p)+1+strlen(name);
    if (new_length>=MAX_PATH) return -TOOBIG;
    if (LIVE[id].item.flags&DIR) {
        for (u32 i=1;i<NODE_COUNT;i++) {
            if (!(LIVE[i].item.flags&USED)) continue;
            u32 len=new_length;
            for (int j=i;j;j=LIVE[j].parent) {
                if (j==id) {
                    if (len>=MAX_PATH) return -TOOBIG;
                    break;
                }
                len+=1+strlen(LIVE[j].item.name);
            }
        }
    }
    begin();
    PENDING[id].parent=p;
    copystr(PENDING[id].item.name,name,sizeof(name));
    return commit();
}
void fs_info(Info *out) {
    out->sectors=out->available=DISK_SECTORS-DATA_START;
    out->nodes=NODE_COUNT;
    out->generation=slots[active].generation;
    out->files=0;
    for (u32 i=0;i<NODE_COUNT;i++) {
        if (!(LIVE[i].item.flags&USED)) continue;
        out->available-=SECTORS(LIVE[i].item.size);
        out->files++;
    }
}
#ifdef BUILDER
int fs_format(void) {
    active=0;
    readonly=false;
    memset(slots,0,sizeof(slots));
    slots[1].magic=MAGIC;
    slots[1].sectors=DISK_SECTORS;
    PENDING[0].item.flags=DIR|USED;
    copystr(PENDING[0].item.name,"/",2);
    if (commit()<0) return -IO;
    begin();
    return commit();
}
int fs_lock(const char *path) {
    int id=walk(ROOT,path,NULL);
    if (id<=0) return -INVALID;
    begin();
    PENDING[id].item.flags|=LOCKED;
    return commit();
}
#endif
