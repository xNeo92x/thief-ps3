// The engine's platform services (libsrc/platform/platform_services.h) on the
// PS3: files, time, locks, messages.
#include <platform_services.h>
#include <platform_io.h>

#include "ps3_files.h"
#include "ps3_render.h"

#include <ps3_base.h>
#include <ps3_small.h>
#include <ps3_thread.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <new>
#include <string>
#include <vector>

#include <malloc.h>
#include <sys/stat.h>
#include <unistd.h>

#include <lv2/process.h>

#undef fopen

// ---- Display ------------------------------------------------------------------

int PlatformGetDisplayModes(ePlatformDisplayScope, sPlatformDisplayMode *modes, int capacity,
   int *native_width, int *native_height)
{
   if (native_width)
      *native_width = kPs3CanvasWidth;
   if (native_height)
      *native_height = kPs3CanvasHeight;
   if (modes && capacity > 0)
   {
      modes[0].width = kPs3CanvasWidth;
      modes[0].height = kPs3CanvasHeight;
      modes[0].bit_depth = 32;
      return 1;
   }
   return 0;
}

float PlatformGetTextScale(void)
{
   return 1.0f;
}

// ---- System ---------------------------------------------------------------------

BOOL PlatformGetMemoryStatus(sPlatformMemoryStatus *status)
{
   if (!status)
      return FALSE;
   std::memset(status, 0, sizeof(*status));
   status->total_physical_bytes = 213u << 20;
   status->available_physical_bytes = Ps3FreeMemory();
   status->load_percent = 100 - status->available_physical_bytes / (status->total_physical_bytes / 100);
   return TRUE;
}

// Values of "HKEY_CURRENT_USER" (settings like the gamma value), in one file.
namespace
{

constexpr const char *kUserValues = "ps3user.cfg";
std::map<std::string, uint32> s_values;
bool s_valuesRead;

void ReadValues()
{
   if (s_valuesRead)
      return;
   s_valuesRead = true;
   FILE *file = std::fopen(kUserValues, "r");
   if (!file)
      return;
   char line[256];
   while (std::fgets(line, sizeof(line), file))
   {
      char *equals = std::strrchr(line, '=');
      if (!equals)
         continue;
      *equals = 0;
      s_values[line] = (uint32)std::strtoul(equals + 1, NULL, 10);
   }
   std::fclose(file);
}

} // namespace

BOOL PlatformReadUserUInt(const char *store, const char *name, uint32 *value)
{
   ReadValues();
   const auto entry = s_values.find(std::string(store ? store : "") + "/" + (name ? name : ""));
   if (entry == s_values.end() || !value)
      return FALSE;
   *value = entry->second;
   return TRUE;
}

BOOL PlatformWriteUserUInt(const char *store, const char *name, uint32 value)
{
   ReadValues();
   const std::string key = std::string(store ? store : "") + "/" + (name ? name : "");
   const auto entry = s_values.find(key);
   if (entry != s_values.end() && entry->second == value)
      return TRUE;
   s_values[key] = value;
   FILE *file = std::fopen(kUserValues, "w");
   if (!file)
      return FALSE;
   for (const auto &item : s_values)
      std::fprintf(file, "%s=%u\n", item.first.c_str(), (unsigned)item.second);
   std::fclose(file);
   return TRUE;
}

const char *PlatformGetLanguageCode(void)
{
   return "en";
}

void PlatformSetBatchMode(BOOL)
{
}

BOOL PlatformBatchMode(void)
{
   return FALSE;
}

void PlatformBatchReportError(const char *title, const char *message)
{
   PlatformShowError(title, message);
}

int PlatformBatchExitCode(void)
{
   return 0;
}

void PlatformShowError(const char *title, const char *message)
{
   Ps3Log("[error] %s: %s\n", title ? title : "Dark Engine", message ? message : "");
}

BOOL PlatformAskYesNo(const char *title, const char *message)
{
   PlatformShowError(title, message);
   return FALSE;
}

int PlatformPopupMenu(const char *const *, int, int, int)
{
   return 0;
}

// Counts from the start of the program: a console that has been on for days would
// give numbers that no longer fit into the engine's floats. Not from 0, because
// the engine takes a 0 for "long ago" (MIN_REFIRE in ambient.c).
static uint64_t s_clockStopped, s_clockLost;

uint32 PlatformMilliseconds(void)
{
   static const uint64_t start = Ps3Ticks();
   const uint64_t now = s_clockStopped ? s_clockStopped : Ps3Ticks();
   return 10000 + (uint32)((now - s_clockLost - start) / (PS3_TIMEBASE_HZ / 1000));
}

// For tests: two pictures of the same moment.
void Ps3StopClock(bool stop)
{
   const uint64_t now = Ps3Ticks();
   if (stop && !s_clockStopped)
      s_clockStopped = now;
   else if (!stop && s_clockStopped)
   {
      s_clockLost += now - s_clockStopped;
      s_clockStopped = 0;
   }
}

void PlatformSuspendApplicationClock(void)
{
}

void PlatformResumeApplicationClock(void)
{
}

uint32 PlatformApplicationResumeGeneration(void)
{
   return 0;
}

uint64_t PlatformCurrentThreadId(void)
{
   return ps3::CurrentThread();
}

int PlatformReadKey(void)
{
   return 0;
}

size_t PlatformAllocationSize(void *allocation)
{
   return allocation ? Ps3BlockSize(allocation) : 0;
}

void PlatformHeapCheck(void)
{
}

void PlatformHeapMinimize(void)
{
}

void *PlatformLoadLibrary(const char *)
{
   return NULL;
}

void *PlatformFindSymbol(void *, const char *)
{
   return NULL;
}

void PlatformUnloadLibrary(void *)
{
}

void PlatformDebugOutput(const char *text)
{
   if (text)
      Ps3LogWrite(text, std::strlen(text));
}

// ---- Diagnostics ------------------------------------------------------------------

const char *PlatformDiagnosticsPath(void)
{
   return PS3_USR_DIR "/thief.log";
}

void PlatformDiagnosticsStartSession(const char *application, int argc, const char *const *argv)
{
   Ps3Log("[main] %s\n", application ? application : "");
   for (int i = 1; i < argc; ++i)
      Ps3Log("[main] argument %s\n", argv[i]);
}

void PlatformDiagnosticsInstallCrashHandlers(void)
{
}

void PlatformDiagnosticsLog(const char *severity, const char *subsystem, const char *message)
{
   Ps3Log("[%s] %s: %s\n", severity ? severity : "INFO", subsystem ? subsystem : "engine", message ? message : "");
}

void PlatformDiagnosticsLogStack(const char *severity, const char *subsystem, int)
{
   PlatformDiagnosticsLog(severity, subsystem, "stack");
   Ps3Backtrace("stack");
}

ePlatformAssertAction PlatformShowAssert(const char *message)
{
   Ps3Log("[assert] %s\n", message ? message : "");
   Ps3Backtrace("assert");
   return kPlatformAssertIgnore;
}

void PlatformDebugBreak(void)
{
   __builtin_trap();
}

void PlatformExitProcess(int status)
{
   std::exit(status);
}

// ---- Text input: there is no keyboard ---------------------------------------------

namespace
{
BOOL s_textInput = FALSE;
}

BOOL PlatformSetClipboardText(const char *)
{
   return FALSE;
}

int PlatformGetClipboardText(char *, int)
{
   return 0;
}

void PlatformSetTextInputActive(BOOL active)
{
   s_textInput = active;
}

BOOL PlatformTextInputActive(void)
{
   return s_textInput;
}

// ---- Files ------------------------------------------------------------------------

BOOL PlatformGetCurrentDirectory(char *path, int capacity)
{
   const char *current = Ps3FilesCurrentDirectory();
   if (!path || (int)std::strlen(current) >= capacity)
      return FALSE;
   std::strcpy(path, current);
   return TRUE;
}

BOOL PlatformGetExecutableDirectory(char *path, int capacity)
{
   if (!path || capacity < (int)sizeof(PS3_USR_DIR))
      return FALSE;
   std::strcpy(path, PS3_USR_DIR);
   return TRUE;
}

BOOL PlatformRunProcess(const char *, const char *const *, int, const char *, tPlatformProcessOutput, void *,
   uint32 *exit_code)
{
   if (exit_code)
      *exit_code = UINT32_MAX;
   return FALSE;
}

BOOL PlatformRelaunchSelf(const char *const *, int, const char *)
{
   return FALSE;
}

BOOL PlatformResolvePath(const char *path, char *resolved, int capacity)
{
   char absolute[1024];
   const int state = Ps3FilesResolve(path, absolute, sizeof(absolute));
   bool exists = state == kPs3FileExists || state == kPs3FileDirectory;
   if (state == kPs3FileOutside)
   {
      struct stat status;
      exists = stat(absolute, &status) == 0;
   }
   // A relative path stays relative, as the engine compares and joins names.
   const char *result = absolute;
   if (path && *path != '/' && *path != '\\')
   {
      const char *current = Ps3FilesCurrentDirectory();
      const size_t length = std::strlen(current);
      if (!strncasecmp(absolute, current, length) && absolute[length] == '/')
         result = absolute + length + 1;
      else if (!strcasecmp(absolute, current))
         result = ".";
   }
   if (!resolved || capacity <= 0 || (int)std::strlen(result) >= capacity)
      return FALSE;
   std::strcpy(resolved, result);
   return exists;
}

namespace
{

std::string Lower(std::string text)
{
   for (char &c : text)
      if (c >= 'A' && c <= 'Z')
         c = (char)(c + 32);
   return text;
}

// Pattern with * and ?, both in lower case.
bool Matches(const char *pattern, const char *text)
{
   for (; *pattern; ++pattern, ++text)
   {
      if (*pattern == '*')
      {
         while (*pattern == '*')
            ++pattern;
         for (;; ++text)
         {
            if (Matches(pattern, text))
               return true;
            if (!*text)
               return false;
         }
      }
      if (!*text || (*pattern != '?' && *pattern != *text))
         return false;
   }
   return !*text;
}

void SplitPattern(const char *pattern, std::string &folder, std::string &name)
{
   std::string text = pattern ? pattern : "";
   std::replace(text.begin(), text.end(), '\\', '/');
   const size_t slash = text.rfind('/');
   folder = slash == std::string::npos ? "." : slash ? text.substr(0, slash) : "/";
   name = Lower(slash == std::string::npos ? text : text.substr(slash + 1));
   if (name == "*.*")
      name = "*";
}

bool CopyFile(const std::string &from, const std::string &to)
{
   FILE *source = std::fopen(from.c_str(), "rb");
   FILE *target = source ? std::fopen(to.c_str(), "wb") : NULL;
   bool ok = target != NULL;
   std::vector<char> buffer(256 * 1024);
   while (ok)
   {
      const size_t length = std::fread(buffer.data(), 1, buffer.size(), source);
      if (!length)
         break;
      ok = std::fwrite(buffer.data(), 1, length, target) == length;
   }
   if (target && std::fclose(target) != 0)
      ok = false;
   if (source)
      std::fclose(source);
   return ok;
}

struct sFind
{
   std::string folder;
   std::vector<sPs3FileInfo> matches;
   size_t index = 0;
};

BOOL Fill(sFind *search, sPlatformFileFind *find)
{
   if (search->index >= search->matches.size())
      return FALSE;
   const sPs3FileInfo &item = search->matches[search->index];
   std::strncpy(find->name, item.name.c_str(), sizeof(find->name) - 1);
   find->name[sizeof(find->name) - 1] = 0;
   find->attributes = item.directory ? kPlatformFileDirectory : 0;
   find->size = 0;
   struct stat status;
   if (!item.directory && stat((search->folder + "/" + item.name).c_str(), &status) == 0)
      find->size = (uint64_t)status.st_size;
   return TRUE;
}

} // namespace

BOOL PlatformCopyFiles(const char *pattern, const char *source_dir, const char *destination_dir)
{
   if (!pattern || !source_dir || !destination_dir)
      return FALSE;
   std::vector<sPs3FileInfo> files;
   if (!Ps3FilesList(source_dir, files))
      return FALSE;
   const std::string wanted = Lower(!std::strcmp(pattern, "*.*") ? "*" : pattern);
   bool copied = false;
   for (const sPs3FileInfo &file : files)
   {
      if (file.directory || !Matches(wanted.c_str(), Lower(file.name).c_str()))
         continue;
      if (!CopyFile(std::string(source_dir) + "/" + file.name, std::string(destination_dir) + "/" + file.name))
         return FALSE;
      copied = true;
   }
   return copied;
}

BOOL PlatformFindFirst(const char *pattern, sPlatformFileFind *find)
{
   if (!pattern || !find)
      return FALSE;
   sFind *search = new (std::nothrow) sFind;
   if (!search)
      return FALSE;
   std::string wanted;
   SplitPattern(pattern, search->folder, wanted);
   std::vector<sPs3FileInfo> files;
   Ps3FilesList(search->folder.c_str(), files);
   for (const sPs3FileInfo &file : files)
      if (Matches(wanted.c_str(), Lower(file.name).c_str()))
         search->matches.push_back(file);
   find->implementation = search;
   if (Fill(search, find))
      return TRUE;
   delete search;
   find->implementation = NULL;
   return FALSE;
}

BOOL PlatformFindNext(sPlatformFileFind *find)
{
   sFind *search = find ? (sFind *)find->implementation : NULL;
   if (!search)
      return FALSE;
   ++search->index;
   return Fill(search, find);
}

void PlatformFindClose(sPlatformFileFind *find)
{
   if (!find)
      return;
   delete (sFind *)find->implementation;
   find->implementation = NULL;
}

// The C library finds files in any case by itself, see ps3_files.h.

EXTERN_C FILE *PlatformFopen(const char *path, const char *mode)
{
   return std::fopen(path, mode);
}

EXTERN_C int PlatformOpen(const char *path, int flags, ...)
{
   int mode = 0666;
   if (flags & O_CREAT)
   {
      va_list arguments;
      va_start(arguments, flags);
      mode = va_arg(arguments, int);
      va_end(arguments);
   }
   return open(path, flags, mode);
}

EXTERN_C int PlatformAccess(const char *path, int)
{
   struct stat status;
   return stat(path, &status);
}

EXTERN_C int PlatformChangeDirectory(const char *path)
{
   return chdir(path);
}

EXTERN_C int PlatformRemoveDirectory(const char *path)
{
   return rmdir(path);
}

EXTERN_C int PlatformUnlink(const char *path)
{
   return unlink(path);
}

// ---- Locks ------------------------------------------------------------------------

BOOL PlatformMutexInit(sPlatformMutex *mutex)
{
   if (!mutex)
      return FALSE;
   mutex->implementation = new (std::nothrow) std::recursive_mutex;
   return mutex->implementation != NULL;
}

void PlatformMutexTerm(sPlatformMutex *mutex)
{
   if (!mutex)
      return;
   delete (std::recursive_mutex *)mutex->implementation;
   mutex->implementation = NULL;
}

void PlatformMutexLock(sPlatformMutex *mutex)
{
   ((std::recursive_mutex *)mutex->implementation)->lock();
}

void PlatformMutexUnlock(sPlatformMutex *mutex)
{
   ((std::recursive_mutex *)mutex->implementation)->unlock();
}

long PlatformAtomicLoad(volatile long *value)
{
   return __atomic_load_n(value, __ATOMIC_SEQ_CST);
}

long PlatformAtomicIncrement(volatile long *value)
{
   return __atomic_add_fetch(value, 1, __ATOMIC_SEQ_CST);
}

long PlatformAtomicDecrement(volatile long *value)
{
   return __atomic_sub_fetch(value, 1, __ATOMIC_SEQ_CST);
}

long PlatformAtomicExchange(volatile long *value, long replacement)
{
   return __atomic_exchange_n(value, replacement, __ATOMIC_SEQ_CST);
}

long PlatformAtomicAdd(volatile long *value, long amount)
{
   return __atomic_fetch_add(value, amount, __ATOMIC_SEQ_CST);
}

long PlatformAtomicCompareExchange(volatile long *value, long replacement, long expected)
{
   __atomic_compare_exchange_n(value, &expected, replacement, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
   return expected;
}
