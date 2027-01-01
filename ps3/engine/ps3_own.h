// What an object has itself: values of properties, and links.
//
// The engine has about 300 properties and 70 kinds of links, each with tables
// of its own. An object has values for ten or twenty properties and links of a
// few kinds, but when it is deleted the engine looks for it in all the tables,
// and some kinds of links have no table by the object that they lead to: there
// it goes through all links of this kind in the world. Here every object has a
// bit for each property, one for each kind of link that starts from it, and one
// for each that leads to it. Where the bit is not set there is nothing.
//
// A bit that is set only means "perhaps": some are left behind.
#pragma once

#include <stdint.h>

#include <objtype.h>
#include <objarray.h>

constexpr int kPs3OwnProperties = 384;
constexpr int kPs3OwnRelations = 128;

struct sPs3OwnValues
{
   uint64_t bits[kPs3OwnProperties / 64] = {};
};

struct sPs3OwnLinks
{
   uint64_t from[kPs3OwnRelations / 64] = {}, to[kPs3OwnRelations / 64] = {};
};

// Both exist from the first kind of link on that the engine creates.
extern cObjArray<sPs3OwnValues> *g_pPs3OwnValues;
extern cObjArray<sPs3OwnLinks> *g_pPs3OwnLinks;

void Ps3OwnInit();
void Ps3OwnTerm();
// Nobody has anything any more. What has been added since has to be entered again.
void Ps3OwnForgetValues();
void Ps3OwnForgetLinks();
// The engine is asked everything: is there something without its bit?
void Ps3OwnCheck();

template <class T>
inline bool Ps3OwnKnows(const cObjArray<T> *table, ObjID obj)
{
   return obj >= table->Bounds().min && obj < table->Bounds().max;
}

// ---- Properties ------------------------------------------------------------

inline void Ps3HasValue(ObjID obj, unsigned property)
{
   if (property < (unsigned)kPs3OwnProperties && g_pPs3OwnValues && Ps3OwnKnows(g_pPs3OwnValues, obj))
      (*g_pPs3OwnValues)[obj].bits[property / 64] |= 1ull << (property % 64);
}

inline void Ps3HasNoValue(ObjID obj, unsigned property)
{
   if (property < (unsigned)kPs3OwnProperties && g_pPs3OwnValues && Ps3OwnKnows(g_pPs3OwnValues, obj))
      (*g_pPs3OwnValues)[obj].bits[property / 64] &= ~(1ull << (property % 64));
}

inline bool Ps3MayHaveValue(ObjID obj, unsigned property)
{
   if (property >= (unsigned)kPs3OwnProperties || !g_pPs3OwnValues || !Ps3OwnKnows(g_pPs3OwnValues, obj))
      return true;
   return (*g_pPs3OwnValues)[obj].bits[property / 64] >> (property % 64) & 1;
}

// These properties do more when an object is deleted than to delete its value.
void Ps3TellAlways(unsigned property);
bool Ps3IsToldAlways(unsigned property);

// ---- Links -----------------------------------------------------------------

// The kinds of links that are entered here. Some others follow from the values
// of a property: what they lead to is not known.
extern uint64_t g_ps3KnownRelations[kPs3OwnRelations / 64];
void Ps3RelationKnown(unsigned relation);

inline bool Ps3RelationIsKnown(unsigned relation)
{
   return relation < (unsigned)kPs3OwnRelations && (g_ps3KnownRelations[relation / 64] >> (relation % 64) & 1);
}

extern unsigned g_ps3LinksEntered; // counts them

inline void Ps3HasLink(ObjID source, ObjID dest, unsigned relation)
{
   ++g_ps3LinksEntered;
   if (relation >= (unsigned)kPs3OwnRelations || !g_pPs3OwnLinks)
      return;
   const uint64_t bit = 1ull << (relation % 64);
   if (Ps3OwnKnows(g_pPs3OwnLinks, source))
      (*g_pPs3OwnLinks)[source].from[relation / 64] |= bit;
   if (Ps3OwnKnows(g_pPs3OwnLinks, dest))
      (*g_pPs3OwnLinks)[dest].to[relation / 64] |= bit;
}

inline bool Ps3MayHaveLinkFrom(ObjID source, unsigned relation)
{
   if (!Ps3RelationIsKnown(relation) || !g_pPs3OwnLinks || !Ps3OwnKnows(g_pPs3OwnLinks, source))
      return true;
   return (*g_pPs3OwnLinks)[source].from[relation / 64] >> (relation % 64) & 1;
}

inline bool Ps3MayHaveLinkTo(ObjID dest, unsigned relation)
{
   if (!Ps3RelationIsKnown(relation) || !g_pPs3OwnLinks || !Ps3OwnKnows(g_pPs3OwnLinks, dest))
      return true;
   return (*g_pPs3OwnLinks)[dest].to[relation / 64] >> (relation % 64) & 1;
}

// The object has been deleted with all its links of this kind.
inline void Ps3HasNoLinks(ObjID obj, unsigned relation)
{
   if (relation >= (unsigned)kPs3OwnRelations || !g_pPs3OwnLinks || !Ps3OwnKnows(g_pPs3OwnLinks, obj))
      return;
   const uint64_t bit = 1ull << (relation % 64);
   (*g_pPs3OwnLinks)[obj].from[relation / 64] &= ~bit;
   (*g_pPs3OwnLinks)[obj].to[relation / 64] &= ~bit;
}
