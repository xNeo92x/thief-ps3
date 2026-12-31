#include "ps3_files.h"

#include <ps3_base.h>
#include <ps3_thread.h>

#include <algorithm>
#include <map>
#include <string.h>

#include <sys/file.h>
#include <sys/statvfs.h>
#include <errno.h>
#include <ppu-lv2.h>

namespace
{

constexpr u8 kTypeDirectory = 1; // sysFSDirent::d_type

struct sEntry
{
   std::string name; // spelling on the disk
   std::map<std::string, sEntry> children;
   bool directory = false;
};

std::string s_root; // without a slash at the end
std::string s_current;
std::string s_install; // with forward slashes, without one at the end
sEntry s_tree;
ps3::cLock s_lock(false);

struct sGuard
{
   sGuard() { s_lock.Lock(); }
   ~sGuard() { s_lock.Unlock(); }
};

std::string Fold(const char *text, size_t length)
{
   std::string result(text, length);
   for (char &c : result)
      if (c >= 'A' && c <= 'Z')
         c = (char)(c + 32);
   return result;
}

int Scan(const std::string &path, sEntry &entry, int depth)
{
   s32 directory;
   if (depth > 8 || sysLv2FsOpenDir(path.c_str(), &directory) != 0)
      return 0;
   int count = 0;
   sysFSDirent item;
   u64 read;
   while (sysLv2FsReadDir(directory, &item, &read) == 0 && read)
   {
      if (!strcmp(item.d_name, ".") || !strcmp(item.d_name, ".."))
         continue;
      sEntry &child = entry.children[Fold(item.d_name, strlen(item.d_name))];
      child.name = item.d_name;
      child.directory = item.d_type == kTypeDirectory;
      if (child.directory)
         count += Scan(path + "/" + child.name, child, depth + 1);
      else
         ++count;
   }
   sysLv2FsCloseDir(directory);
   return count;
}

// Absolute, with single forward slashes, without "." and "..".
void Normalize(const char *path, std::string &result)
{
   result.clear();
   std::string text = path ? path : "";
   std::replace(text.begin(), text.end(), '\\', '/');
   if (!s_install.empty() && !strncasecmp(text.c_str(), s_install.c_str(), s_install.size()) &&
       (text.size() == s_install.size() || text[s_install.size()] == '/'))
      text.replace(0, s_install.size(), s_root);
   if (text.empty() || text[0] != '/')
      text = s_current + "/" + text;
   size_t position = 0;
   while (position < text.size())
   {
      const size_t end = std::min(text.find('/', position), text.size());
      const size_t length = end - position;
      if (length == 2 && text[position] == '.' && text[position + 1] == '.')
      {
         const size_t cut = result.rfind('/');
         result.resize(cut == std::string::npos ? 0 : cut);
      }
      else if (length && !(length == 1 && text[position] == '.'))
      {
         result += '/';
         result.append(text, position, length);
      }
      position = end + 1;
   }
   if (result.empty())
      result = "/";
}

// Position after the root, or npos outside of it.
size_t InsideRoot(const std::string &path)
{
   if (s_root.empty() || path.size() < s_root.size() ||
       strncasecmp(path.c_str(), s_root.c_str(), s_root.size()) != 0 ||
       (path.size() > s_root.size() && path[s_root.size()] != '/'))
      return std::string::npos;
   return s_root.size();
}

// Walks down the tree as far as the names exist. Corrects their spelling.
sEntry *Walk(std::string &path, size_t position)
{
   sEntry *entry = &s_tree;
   path.replace(0, position, s_root);
   while (position < path.size())
   {
      const size_t start = position + 1;
      const size_t end = std::min(path.find('/', start), path.size());
      if (end == start)
         break;
      const auto child = entry->children.find(Fold(path.c_str() + start, end - start));
      if (child == entry->children.end())
         return NULL;
      entry = &child->second;
      path.replace(start, end - start, entry->name);
      position = end;
   }
   return entry;
}

} // namespace

int Ps3FilesInit(const char *root)
{
   sGuard guard;
   s_root = root;
   s_current = root;
   s_tree = sEntry();
   s_tree.directory = true;
   return Scan(s_root, s_tree, 0);
}

void Ps3FilesSetInstallPath(const char *path)
{
   sGuard guard;
   s_install = path;
   std::replace(s_install.begin(), s_install.end(), '\\', '/');
   while (!s_install.empty() && s_install.back() == '/')
      s_install.pop_back();
}

int Ps3FilesResolve(const char *path, char *result, size_t size)
{
   sGuard guard;
   std::string text;
   Normalize(path, text);
   int state = kPs3FileOutside;
   const size_t position = InsideRoot(text);
   if (position != std::string::npos)
   {
      const sEntry *entry = Walk(text, position);
      state = !entry ? kPs3FileMissing : entry->directory ? kPs3FileDirectory : kPs3FileExists;
   }
   if (text.size() >= size)
   {
      if (size)
         *result = 0;
      return kPs3FileMissing;
   }
   memcpy(result, text.c_str(), text.size() + 1);
   return state;
}

int Ps3FilesChangeDirectory(const char *path)
{
   char resolved[1024];
   const int state = Ps3FilesResolve(path, resolved, sizeof(resolved));
   if (state != kPs3FileDirectory && state != kPs3FileOutside)
      return -1;
   sGuard guard;
   s_current = resolved;
   return 0;
}

const char *Ps3FilesCurrentDirectory(void)
{
   return s_current.c_str();
}

void Ps3FilesAdded(const char *absolutePath, int directory)
{
   sGuard guard;
   std::string text = absolutePath;
   size_t position = InsideRoot(text);
   if (position == std::string::npos)
      return;
   sEntry *entry = &s_tree;
   while (position < text.size())
   {
      const size_t start = position + 1;
      const size_t end = std::min(text.find('/', start), text.size());
      const std::string name = text.substr(start, end - start);
      if (name.empty())
         break;
      sEntry &child = entry->children[Fold(name.c_str(), name.size())];
      if (child.name.empty())
         child.name = name;
      child.directory = end < text.size() || directory;
      entry = &child;
      position = end;
   }
}

void Ps3FilesRemoved(const char *absolutePath)
{
   sGuard guard;
   std::string text = absolutePath;
   const size_t position = InsideRoot(text);
   const size_t cut = text.rfind('/');
   if (position == std::string::npos || cut == std::string::npos || cut < position)
      return;
   const std::string name = Fold(text.c_str() + cut + 1, text.size() - cut - 1);
   text.resize(cut);
   sEntry *parent = Walk(text, position);
   if (parent)
      parent->children.erase(name);
}

bool Ps3FilesList(const char *folder, std::vector<sPs3FileInfo> &result)
{
   sGuard guard;
   result.clear();
   std::string text;
   Normalize(folder, text);
   const size_t position = InsideRoot(text);
   if (position == std::string::npos)
      return false;
   const sEntry *entry = Walk(text, position);
   if (!entry || !entry->directory)
      return false;
   for (const auto &child : entry->children)
      result.push_back({child.second.name, child.second.directory});
   return true;
}

extern "C" int statvfs(const char *, struct statvfs *info)
{
   u64 total = 0, available = 0;
   lv2syscall3(840, (u64)(s_root.empty() ? "/dev_hdd0" : s_root.c_str()), (u64)&total, (u64)&available);
   if ((s32)p1 != 0)
   {
      errno = EIO;
      return -1;
   }
   info->f_frsize = 1;
   info->f_bavail = available;
   return 0;
}
