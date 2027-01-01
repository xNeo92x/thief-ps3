// Who inherits from whom, in tables.
//
// What an object does not have itself (a property, a kind of link: a "trait")
// it gets from its parents, its archetype and its metaproperties, and they get
// it from theirs. The engine looks for this donor thousands of times per
// frame. Its own way goes through lists and through a cache of 1,024 entries
// in three hash tables and lists. Here every object has its parents next to
// each other, and every parent a row with the answer for each trait.
#pragma once

#include <objtype.h>
#include <objarray.h>
#include <traitln_.h>

enum
{
   kPs3OwnerUnknown = -32768, // nobody has asked yet
   kPs3MoreParents = -32768   // from here on: see GetObjectMetaPropLinks()
};

constexpr int kPs3Parents = 3;
constexpr unsigned kPs3AllTraits = ~0u;

struct sPs3Heredity
{
   // For each trait the first object that has it: this one or, in the order of
   // the search, somebody that it inherits from. 0: nobody has it. NULL: nobody
   // has asked for anything.
   short *owners = NULL;
   short parents[kPs3Parents] = {}; // the most important first, 0 after the last
   unsigned short heirs = 0;        // links that have this object as the parent
};

typedef cObjArray<sPs3Heredity> cPs3Heredity;
extern cPs3Heredity *g_pPs3Heredity; // there is one as long as there are inheritance links

inline sPs3Heredity &Ps3Heredity(ObjID obj)
{
   return (*g_pPs3Heredity)[obj];
}

// For the database of the inheritance links.
void Ps3HeredityInit();
void Ps3HeredityTerm();
void Ps3HeredityReset(); // there are no links any more
void Ps3ParentsChanged(ObjID obj, const MetaPropLinks *links);

// A trait with this number exists.
void Ps3TraitAdded(unsigned trait);
// While a database is being loaded nothing is kept.
void Ps3OwnersEnable(bool on);
// The place for the answer for a trait. NULL: do without.
short *Ps3OwnerEntry(ObjID obj, unsigned trait);
// Something has changed for an object, or for all (OBJ_NULL): what others
// inherit from it or through it is not known any more.
void Ps3OwnersForget(ObjID obj, unsigned trait);
