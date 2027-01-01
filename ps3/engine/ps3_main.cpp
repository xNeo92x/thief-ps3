// Start of the game on the PS3, instead of src/entry/main.cpp.
//
// The game data lies in USRDIR/THIEF. USRDIR/arguments.txt may hold arguments
// for the engine, one per line (for example quickstart=MISS1.MIS), and a line
// commands=... with console commands for the first frame (ps3_events.h).
// USRDIR/once.txt is the same for the next start only (tools/ps3/ps3.py).
#include "ps3_events.h"
#include "ps3_ahead.h"
#include "ps3_files.h"

#include <platform_services.h>

#include <debug_text.h>
#include <ps3_base.h>
#include <ps3_small.h>
#include <ps3_thread.h>
#include <rsx_device.h>

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <sys/stat.h>
#include <vector>

#include <lv2/process.h>
#include <sys/process.h>
#include <sys/thread.h>

extern "C" int LGAPI _AppMain(int argc, const char *argv[]);

extern "C" {
int _g_referenceEntryPoint = 0;
void Ps3StdioHook(int on);
}

#define PS3_DATA_DIR PS3_USR_DIR "/THIEF"

namespace
{

// The engine puts large tables on the stack; the main thread's stack is small. This one is
// still there when an error has ended the thread, see ps3_watch.cpp.
alignas(16) char s_engineStack[4 * 1024 * 1024];

std::vector<std::string> s_arguments;
volatile bool s_returned;

void ReadArguments(const char *name)
{
   FILE *file = fopen(name, "r");
   if (!file)
      return;
   std::vector<char> buffer(64 * 1024); // a list of commands can be long
   char *line = buffer.data();
   while (fgets(line, (int)buffer.size(), file))
   {
      line[strcspn(line, "\r\n")] = 0;
      if (!strncmp(line, "commands=", 9))
         Ps3ConsoleQueue(line + 9);
      else if (line[0] && line[0] != '#')
         s_arguments.push_back(line);
   }
   fclose(file);
}

// Shows a text until the user leaves the program.
void ShowMessage(const char *text)
{
   Ps3Log("[main] %s\n", text);
   if (!rsx::Init() || !rsx::DebugTextInit())
      return;
   while (Ps3SystemPoll())
   {
      rsx::BeginFrame();
      gcmContextData *context = rsx::Context();
      rsxSetClearColor(context, 0xff101820);
      rsxClearSurface(context, GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B | GCM_CLEAR_A | GCM_CLEAR_Z);
      rsx::DebugText(120, 120, 3, 0xffffffff, "Thief Gold");
      rsx::DebugText(120, 220, 2, 0xffe0c0ff, "%s", text);
      rsx::DebugText(120, 980, 2, 0x808080ff, "PS button, Quit game: back to the XMB");
      rsx::DebugTextFlush();
      rsx::EndFrame();
   }
   rsx::Shutdown();
}

bool Exists(const char *name)
{
   struct stat info;
   return stat(name, &info) == 0;
}

const char *GameProfile()
{
   if (!Exists("cam.cfg"))
      return NULL;
   if (Exists("miss18.mis"))
      return "gold";
   if (Exists("miss8.mis"))
      return "thief2";
   return Exists("dark.gam") ? "tdp" : NULL;
}

// install.cfg names the folder the game was installed in on the PC.
void ReadInstallPath()
{
   FILE *file = fopen("install.cfg", "r");
   if (!file)
      return;
   char line[512];
   while (fgets(line, sizeof(line), file))
   {
      if (strncasecmp(line, "install_path", 12) || !isspace((unsigned char)line[12]))
         continue;
      char *start = line + 12, *end = line + strlen(line);
      while (isspace((unsigned char)*start))
         ++start;
      while (end > start && isspace((unsigned char)end[-1]))
         --end;
      *end = 0;
      // A path like "." or "\\" would match too much.
      if (end - start > 3)
         Ps3FilesSetInstallPath(start);
      break;
   }
   fclose(file);
}

void Engine()
{
   Ps3SmallStart();
   std::vector<const char *> arguments;
   for (const std::string &argument : s_arguments)
      arguments.push_back(argument.c_str());
   PlatformDiagnosticsStartSession(arguments[0], (int)arguments.size(), arguments.data());
   Ps3WatchStart(s_engineStack);
   const int result = _AppMain((int)arguments.size(), arguments.data());
   Ps3WatchStop();
   Ps3Log("[main] the engine returned %d\n", result);
   s_returned = true;
}

void EngineThread(void *)
{
   Ps3CallOnStack(Engine, s_engineStack, sizeof(s_engineStack));
   sysThreadExit(0);
}

// An error in the engine's thread (an access to memory that does not exist) ends only this
// thread, and nobody is told. Then nothing of the engine must run any more, not even what it
// has registered with atexit(): the thread may have held any lock.
void WaitForEngine(u64 thread)
{
   s32 priority;
   while (!s_returned && sysThreadGetPriority(thread, &priority) == 0)
      ps3::Sleep(20000);
   if (!s_returned)
   {
      Ps3WatchEnded();
      Ps3LogShutdown();
      sysProcessExit(1);
   }
   ps3::JoinThread(thread);
}

// The program ends here, after everything the engine has registered with atexit() and
// before the destructors of global objects. Those would destroy locks that other
// threads still wait for, and that never returns. The system takes back everything.
void Leave()
{
   fflush(NULL);
   Ps3Log("[main] end\n");
   Ps3LogShutdown();
   sysProcessExit(0);
}

} // namespace

int main(int, const char **)
{
   atexit(Leave);
   Ps3LogInit(PS3_USR_DIR "/thief.log");
   Ps3StdioHook(1);
   Ps3CrashInit();
   Ps3SystemInit();
   Ps3Log("[main] Thief Gold for the PS3, built " __DATE__ " " __TIME__ ", %u MB free\n", Ps3FreeMemory() >> 20);
   s_arguments.push_back(PS3_USR_DIR "/EBOOT.BIN");
   ReadArguments(PS3_USR_DIR "/arguments.txt");
   ReadArguments(PS3_USR_DIR "/once.txt");
   remove(PS3_USR_DIR "/once.txt");
   for (size_t i = 1; i < s_arguments.size(); ++i)
      Ps3Log("[main] argument %s\n", s_arguments[i].c_str());

   const u64 start = Ps3Ticks();
   const int files = Ps3FilesInit(PS3_DATA_DIR);
   Ps3AheadInit();
   Ps3FilesHook();
   Ps3FilesChangeDirectory(PS3_DATA_DIR);
   const char *profile = files > 0 ? GameProfile() : NULL;
   Ps3Log("[main] %d files in " PS3_DATA_DIR " (%u ms), game \"%s\"\n", files,
      Ps3TicksToUs(Ps3Ticks() - start) / 1000, profile ? profile : "");
   if (profile)
   {
      ReadInstallPath();
      setenv("DARK_GAME_PROFILE", profile, 1);
      setenv("DARK_GAME_PATH", PS3_DATA_DIR, 1);
      setenv("DARK_CONTENT_MODE", "vanilla", 1);
      unsetenv("DARK_CONTENT_PICKER");
      const u64 thread = ps3::StartThread(EngineThread, NULL, 1001, 64 * 1024, "engine");
      if (thread)
         WaitForEngine(thread);
   }
   else
      ShowMessage("The game data is missing.\n\n"
                  "Copy the contents of your Thief Gold folder (cam.cfg, dark.gam,\n"
                  "miss1.mis, RES, ...) to\n\n   " PS3_DATA_DIR "\n\nand start the game again.");
   return 0;
}

// ---- Functions the C++ library's file system needs and the PS3 lacks ----------------

extern "C" {

int symlink(const char *, const char *)
{
   errno = ENOSYS;
   return -1;
}

ssize_t readlink(const char *, char *, size_t)
{
   errno = EINVAL; // not a link
   return -1;
}

long pathconf(const char *, int)
{
   return 1024;
}

int fchmod(int, mode_t)
{
   return 0;
}

int fchmodat(int, const char *, mode_t, int)
{
   return 0;
}

} // extern "C"
