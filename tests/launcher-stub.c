/* This host-only test executable stands in for either WinGet or QEMU.
   It never downloads or installs anything. All files live in the test folder. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    char path[4096];
    if (!GetModuleFileNameA(NULL,path,sizeof(path))) return 71;
    const char *logfile=getenv("ASTRA_TEST_LOG");
    if (!logfile) return 72;
    FILE *log=fopen(logfile,"a");
    if (!log) return 73;
    fprintf(log,"%s",path);
    for (int i=1;i<argc;i++) fprintf(log," %s",argv[i]);
    fputc('\n',log);
    fclose(log);
    if (!_stricmp(strrchr(path,'\\')+1,"winget.exe")) {
        const char *target=getenv("ASTRA_TEST_TARGET");
        if (!target || !CopyFileA(path,target,TRUE)) return 74;
        return getenv("ASTRA_TEST_CURRENT") ? -1978335189 : 0;
    }
    return GetFileAttributesA("astra.img")==INVALID_FILE_ATTRIBUTES?75:0;
}
