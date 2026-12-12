#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fs.h"

static u8 disk[DISK_SECTORS*512];
static u8 elf[MAX_FILE];

bool cwd_busy(int id) { (void)id; return false; }
int disk_read(u32 lba,u32 count,void *buf) {
    if (lba>=DISK_SECTORS || count>DISK_SECTORS-lba) return -IO;
    memcpy(buf,disk+512*lba,count*512);
    return 0;
}
int disk_write(u32 lba,u32 count,const void *buf) {
    if (lba<FS_START || lba>=DISK_SECTORS || count>DISK_SECTORS-lba) return -IO;
    memcpy(disk+512*lba,buf,count*512);
    return 0;
}
int disk_flush(void) { return 0; }
static void check(int r) {
    if (r<0) { fprintf(stderr,"mkimage: %s\n",error(r)); exit(1); }
}
static size_t load(const char *path,u8 *ptr,size_t cap) {
    FILE *fp=fopen(path,"rb");
    if (!fp) { perror(path); exit(1); }
    size_t n=fread(ptr,1,cap,fp);
    if (!n || fgetc(fp)!=EOF || ferror(fp)) { fprintf(stderr,"Bad input %s\n",path); exit(1); }
    fclose(fp);
    return n;
}
static void add_text(const char *name,const char *s) { check(fs_save(0,name,s,strlen(s))); }
int main(int argc,char **argv) {
    if (argc<6) return 2;
    load(argv[2],disk,512);
    load(argv[3],disk+512,2048);
    size_t kernel=load(argv[4],disk+5*512,393216);
    check(fs_format());
    check(fs_mkdir(0,"/bin"));
    check(fs_mkdir(0,"/home"));
    for (int i=5;i<argc;i++) {
        const char *name=strrchr(argv[i],'/');
        char path[MAX_PATH];
        snprintf(path,sizeof(path),"/bin/%s",name?name+1:argv[i]);
        size_t n=load(argv[i],elf,sizeof(elf));
        check(fs_save(0,path,elf,n));
        check(fs_lock(path));
    }
    check(fs_lock("/bin"));
    add_text("/home/welcome.txt",
        "Welcome to Astra.\n\n"
        "F1 Terminal   F2 Files   F3 Monitor   F4 Notes\n"
        "Each workspace runs independently. Ctrl+T cycles them over serial.\n"
        "Type help for commands, or try the following.\n\n"
        "  echo Hello from Astra > message\n"
        "  cat message | upper\n"
        "  edit message\n"
        "  ls /bin\n"
        "  selftest\n\n"
        "Save in the editor with Ctrl+S. Quit with Ctrl+Q.\n"
        "Use poweroff to stop the VM. Changes live on the disk image.\n");
    add_text("/home/notes.txt","My notes\n\n");
    check(fs_mount());
    int n=fs_check();
    check(n);
    FILE *fp=fopen(argv[1],"wb");
    if (!fp || fwrite(disk,1,sizeof(disk),fp)!=sizeof(disk) || fclose(fp)) {
        perror(argv[1]); return 1;
    }
    printf("Astra | %zu-byte kernel | %d verified files | %zu-byte disk\n",kernel,n,sizeof(disk));
}
