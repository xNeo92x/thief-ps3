// Free space on a drive (ps3/engine/ps3_files.cpp).
#ifndef PS3_SYS_STATVFS_H
#define PS3_SYS_STATVFS_H

#ifdef __cplusplus
extern "C" {
#endif

struct statvfs
{
   unsigned long f_frsize;
   unsigned long f_bavail;
};

int statvfs(const char *path, struct statvfs *info);

#ifdef __cplusplus
}
#endif

#endif // PS3_SYS_STATVFS_H
