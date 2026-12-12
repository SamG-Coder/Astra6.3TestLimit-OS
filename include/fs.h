#pragma once
#include "abi.h"

#define DISK_SECTORS 16384u
#define FS_START 1024u
#define SLOT_SIZE 32u
#define DATA_START (FS_START+SLOT_SIZE*2)
#define NODE_COUNT 255u
#define ROOT 0

int disk_read(u32 sector, u32 count, void *data);
int disk_write(u32 sector, u32 count, const void *data);
int disk_flush(void);
bool cwd_busy(int id);
int fs_mount(void);
int fs_dir(int cwd, const char *path);
int fs_pwd(int cwd, char *buf);
int fs_stat(int cwd, const char *path, Entry *out);
int fs_list(int cwd, const char *path, u32 index, Entry *out);
int fs_load(int cwd, const char *path, void *buf, u32 cap);
int fs_image(int cwd, const char *path, const void **data);
int fs_save(int cwd, const char *path, const void *buf, u32 len);
int fs_mkdir(int cwd, const char *path);
int fs_remove(int cwd, const char *path);
int fs_move(int cwd, const char *from, const char *to);
int fs_check(void);
void fs_info(Info *out);
#ifdef BUILDER
int fs_format(void);
int fs_lock(const char *path);
#endif
