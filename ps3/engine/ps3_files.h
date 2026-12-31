// The game's view of the file system.
//
// The engine works with relative paths, a current directory and names whose
// case does not matter. The PS3 has none of that. The C library's table of
// system calls is hooked, so fopen, open, stat, opendir and the C++ streams all
// see: a current directory, names in any case, and an index of the data folder
// that answers "no such file" without asking the disk.
#ifndef PS3_FILES_H
#define PS3_FILES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum
{
   kPs3FileOutside = -1, // not below the data folder: ask the system
   kPs3FileMissing = 0,
   kPs3FileExists = 1,
   kPs3FileDirectory = 2
};

// Reads the names below the data folder. Returns the number of files.
int Ps3FilesInit(const char *root);

// The folder of the game on the computer it was installed on, for example
// C:\\Program Files\\Thief Gold. Paths in there mean the data folder: the game's
// install.cfg names its resources that way.
void Ps3FilesSetInstallPath(const char *path);

// Makes an absolute path with the spelling of the disk. If the file does not
// exist, the existing folders have the right spelling and the rest stays.
int Ps3FilesResolve(const char *path, char *result, size_t size);

int Ps3FilesChangeDirectory(const char *path);
const char *Ps3FilesCurrentDirectory(void);

// Keeps the index up to date.
void Ps3FilesAdded(const char *absolutePath, int directory);
void Ps3FilesRemoved(const char *absolutePath);

void Ps3FilesHook(void);

#ifdef __cplusplus
}

#include <string>
#include <vector>

struct sPs3FileInfo
{
   std::string name;
   bool directory;
};
// The files and folders directly in a folder, sorted by name.
bool Ps3FilesList(const char *folder, std::vector<sPs3FileInfo> &result);
#endif

#endif // PS3_FILES_H
