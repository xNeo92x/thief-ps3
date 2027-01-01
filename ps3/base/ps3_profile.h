// How long the parts of a frame take. Only in builds with the CMake option
// PS3_PROFILE: there the engine's Tracy macros (ps3/profile/tracy) lead here.
//
//   PS3_BUILD=build-profile tools/ps3/build.sh thief2
//
// The console command "!zones [seconds] [ms]" measures and prints the tree of
// zones: the mean of all frames and the longest frame, without zones shorter
// than the second number.
#ifndef PS3_PROFILE_H
#define PS3_PROFILE_H

#ifdef __cplusplus
extern "C" {
#endif

// Only the thread that runs the engine's frames is measured.
void Ps3ZoneBegin(const char *name);
// Gives the innermost zone another name.
void Ps3ZoneRename(const char *name);
void Ps3ZoneEnd(void);

void Ps3ZoneCommand(const char *arguments);

#ifdef __cplusplus
}
#endif

#endif // PS3_PROFILE_H
