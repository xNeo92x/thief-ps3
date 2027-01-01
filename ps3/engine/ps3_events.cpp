// System events and the remote console, called once per frame by the game shell.
#include <sdl_events.h>

#include "ps3_ahead.h"
#include "ps3_events.h"
#include "ps3_gamepad.h"
#include "ps3_render.h"
#include "ps3_sound.h"

#include <event_bridge.h>
#include <gamepad.h>
#include <ps3_base.h>
#include <ps3_small.h>
#include <ps3_profile.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

extern "C" void CommandExecute(char *command);
extern "C" uint32_t dbSave(const char *file, uint32_t parts);
extern "C" int Ps3WorldCommand(const char *name, const char *arguments); // ps3_world.h
extern "C" int Ps3ModelCommand(const char *name, const char *arguments); // ps3_model.h

#ifdef DARK_TEST_COMMANDS
// ps3_test.cpp
extern "C" int Ps3TestCommand(const char *name, const char *arguments);
extern "C" void Ps3TestFrame(void);
#else
static int Ps3TestCommand(const char *, const char *) { return 0; }
static void Ps3TestFrame(void) {}
#endif

namespace
{

// ---- Remote console -----------------------------------------------------------
//
// Lines sent by tools/ps3/console.py are engine commands ("quit_game",
// "add_hp -5"). Lines with "!" belong to the port:
//   !pad cross up l2 ... [ms]   holds buttons
//   !stick lx ly rx ry [ms]     holds the sticks, -1..1, up is positive
//   !release                    lets go of everything
//   !wait ms                    delays the following lines
//   !frames n                   delays them by this many pictures
//   !shot [name]                writes the next picture to USRDIR/name.ppm
//   !savedb name [hex]          writes the object database to USRDIR/name;
//                               hex: the parts, see edbFiletype_
//   !record name seconds        writes what is played to USRDIR/name.raw
//   !sounds 0|1                 prints every sound that starts
//   !mute 0|1                   silent output
//   !level 0.001                the same, but a recording can still be made
//   !stats                      prints the [frames] line now
//   !disk [0|1]                 how often the game had to wait for the disk since the
//                               last time; 1 logs every wait, see ps3_ahead.h
//   !small [0|1]                the memory in small blocks; 0: ask the C library for
//                               them, see ps3_small.cpp
//   !gpu 0|1                    the RSX begins when a picture is complete: then
//                               [frames] shows how long it really works
//   !aniso 1|2|4                samples of the texture filter
//   !world 0|1                  who draws the level: the engine or ps3_world.c
//   !models 0|1                 the same for objects, creatures and particles
//   !world list kind            cells with sky (1) or water (2)
//   !world cells                the cells of the next picture, near ones first
//   !fog feet [r g b]           fills the whole level with fog that ends at this distance
//   !leaks [all]                which memory was not freed, see ps3_leaks.c
//   !zones [seconds] [ms]       how long the parts of a frame take, see ps3_profile.h
//   !hitches [ms]               one line for each frame that takes longer than this
//   !go, !look, !where, !clock, !send ...   see ps3_test.cpp
//   !exit, quit                 leaves the program

struct sPadName
{
   const char *name;
   int button;
};

const sPadName kNames[] = {{"cross", kGamepadButtonA}, {"circle", kGamepadButtonB}, {"square", kGamepadButtonX},
   {"triangle", kGamepadButtonY}, {"l1", kGamepadButtonLeftShoulder}, {"r1", kGamepadButtonRightShoulder},
   {"select", kGamepadButtonView}, {"start", kGamepadButtonMenu}, {"l3", kGamepadButtonLeftStick},
   {"r3", kGamepadButtonRightStick}, {"up", kGamepadButtonDpadUp}, {"down", kGamepadButtonDpadDown},
   {"left", kGamepadButtonDpadLeft}, {"right", kGamepadButtonDpadRight}, {"l2", kGamepadButtonLeftTrigger},
   {"r2", kGamepadButtonRightTrigger}};

sGamepadRawState s_test;
uint64_t s_padEnd;   // 0: until "!release"
uint64_t s_stickEnd;
uint64_t s_waitEnd;
unsigned s_waitFrame, s_waitFrames; // the first one, and how many
bool s_exit;
std::string s_queue;

uint64_t After(int milliseconds)
{
   return milliseconds > 0 ? Ps3Ticks() + (uint64_t)milliseconds * (PS3_TIMEBASE_HZ / 1000) : 0;
}

void PadCommand(char *arguments)
{
   int time = 0;
   s_test.buttons = 0;
   s_test.left_trigger = s_test.right_trigger = 0;
   for (char *word = strtok(arguments, " "); word; word = strtok(NULL, " "))
   {
      if (*word >= '0' && *word <= '9')
      {
         time = atoi(word);
         continue;
      }
      bool known = false;
      for (const sPadName &item : kNames)
         if (!strcmp(item.name, word))
         {
            known = true;
            if (item.button == kGamepadButtonLeftTrigger)
               s_test.left_trigger = 255;
            else if (item.button == kGamepadButtonRightTrigger)
               s_test.right_trigger = 255;
            else
               s_test.buttons |= 1u << item.button;
         }
      if (!known)
         Ps3Log("[console] unknown button %s\n", word);
   }
   s_padEnd = After(time);
}

void StickCommand(const char *arguments)
{
   float axis[4] = {};
   int time = 0;
   sscanf(arguments, "%f %f %f %f %d", &axis[0], &axis[1], &axis[2], &axis[3], &time);
   s_test.left_x = (int)(axis[0] * 32767.0f);
   s_test.left_y = (int)(axis[1] * 32767.0f);
   s_test.right_x = (int)(axis[2] * 32767.0f);
   s_test.right_y = (int)(axis[3] * 32767.0f);
   s_stickEnd = After(time);
}

bool NextLine(char *line, size_t size)
{
   if (s_queue.empty())
      return Ps3ConsoleRead(line, size);
   const size_t end = s_queue.find(';');
   snprintf(line, size, "%s", s_queue.substr(0, end).c_str());
   s_queue.erase(0, end == std::string::npos ? end : end + 1);
   return true;
}

void SaveDatabase(const char *arguments)
{
   char name[64] = "database.cow";
   unsigned parts = 0x71f00; // kFiletypeAll
   sscanf(arguments, "%63s %x", name, &parts);
   const std::string path = std::string(PS3_USR_DIR "/") + name;
   Ps3Log("[console] %s: %x\n", path.c_str(), dbSave(path.c_str(), parts));
}

void Command(char *line)
{
   if (!strcmp(line, "quit"))
   {
      s_exit = true;
      return;
   }
   if (*line != '!')
   {
      Ps3Log("[console] %s\n", line);
      CommandExecute(line);
      return;
   }
   char *arguments = strchr(line, ' ');
   if (arguments)
      *arguments++ = 0;
   else
      arguments = line + strlen(line);
   if (!strcmp(line, "!pad"))
      PadCommand(arguments);
   else if (!strcmp(line, "!stick"))
      StickCommand(arguments);
   else if (!strcmp(line, "!release"))
      memset(&s_test, 0, sizeof(s_test));
   else if (!strcmp(line, "!wait"))
      s_waitEnd = After(atoi(arguments));
   else if (!strcmp(line, "!frames"))
   {
      s_waitFrame = Ps3RenderFrameNumber();
      s_waitFrames = (unsigned)atoi(arguments);
   }
   else if (!strcmp(line, "!shot"))
      Ps3RenderScreenshot(*arguments ? arguments : "shot");
   else if (!strcmp(line, "!disk"))
      Ps3AheadReport(arguments);
   else if (!strcmp(line, "!small"))
   {
      if (*arguments)
         Ps3SmallUse(atoi(arguments) != 0);
      Ps3SmallPrint();
   }
   else if (!strcmp(line, "!savedb"))
      SaveDatabase(arguments);
#ifdef PS3_FIND_LEAKS
   else if (!strcmp(line, "!leaks"))
      Ps3PrintLeaks(*arguments != 0);
#endif
#ifdef PS3_PROFILE
   else if (!strcmp(line, "!zones"))
      Ps3ZoneCommand(arguments);
   else if (!strcmp(line, "!hitches"))
      Ps3ZoneHitches(arguments);
#endif
   else if (!strcmp(line, "!exit"))
      s_exit = true;
   else if (!Ps3RenderCommand(line + 1, arguments) && !Ps3SoundCommand(line + 1, arguments) &&
            !Ps3WorldCommand(line + 1, arguments) && !Ps3ModelCommand(line + 1, arguments) &&
            !Ps3TestCommand(line + 1, arguments))
      Ps3Log("[console] unknown command %s\n", line);
}

// For pictures: a count of them, or one that is to be saved.
bool Waiting()
{
   if (Ps3RenderFrameNumber() - s_waitFrame >= s_waitFrames)
      s_waitFrames = 0;
   return s_waitFrames || Ps3RenderScreenshotPending();
}

void PollConsole()
{
   const uint64_t now = Ps3Ticks();
   if (s_padEnd && now >= s_padEnd)
   {
      s_test.buttons = 0;
      s_test.left_trigger = s_test.right_trigger = 0;
      s_padEnd = 0;
   }
   if (s_stickEnd && now >= s_stickEnd)
   {
      s_test.left_x = s_test.left_y = s_test.right_x = s_test.right_y = 0;
      s_stickEnd = 0;
   }
   if (now >= s_waitEnd)
   {
      s_waitEnd = 0;
      char line[512];
      while (!s_waitEnd && !Waiting() && NextLine(line, sizeof(line)))
         if (*line)
         {
            s_test.connected = 1;
            Command(line);
         }
   }
   Ps3PadSetTestInput(&s_test);
   Ps3TestFrame();
}

} // namespace

void Ps3ConsoleQueue(const char *commands)
{
   if (!s_queue.empty())
      s_queue += ';';
   s_queue += commands;
}

bool DarkPumpSDLEvents()
{
   if (!Ps3SystemPoll())
      s_exit = true;
   PollConsole();
   return s_exit;
}

bool DarkPumpMovieEvents(bool allowSkip, const char *)
{
   return DarkPumpSDLEvents() || (allowSkip && Ps3PadSkipPressed());
}
