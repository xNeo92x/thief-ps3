// The part of Tracy's interface that the engine uses, see ps3/base/ps3_profile.h.
#ifndef PS3_TRACY_C_H
#define PS3_TRACY_C_H

#include <ps3_profile.h>

#define TracyCZoneN(context, name, active) Ps3ZoneBegin(name)
#define TracyCZoneEnd(context) Ps3ZoneEnd()

#endif // PS3_TRACY_C_H
