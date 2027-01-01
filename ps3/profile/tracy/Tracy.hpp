// The part of Tracy's interface that the engine uses, see ps3/base/ps3_profile.h.
#ifndef PS3_TRACY_HPP
#define PS3_TRACY_HPP

#include <ps3_profile.h>

struct sPs3ZoneScope
{
   explicit sPs3ZoneScope(const char *name) { Ps3ZoneBegin(name); }
   ~sPs3ZoneScope() { Ps3ZoneEnd(); }
   sPs3ZoneScope(const sPs3ZoneScope &) = delete;
   sPs3ZoneScope &operator=(const sPs3ZoneScope &) = delete;
};

#define PS3_ZONE_JOIN2(a, b) a##b
#define PS3_ZONE_JOIN(a, b) PS3_ZONE_JOIN2(a, b)
#define ZoneScopedN(name) const sPs3ZoneScope PS3_ZONE_JOIN(ps3Zone, __LINE__)(name)
#define ZoneName(name, length) Ps3ZoneRename(name)
#define ZoneText(text, length)
#define ZoneValue(value)
#define TracyPlot(name, value)
#define FrameMark

#endif // PS3_TRACY_HPP
