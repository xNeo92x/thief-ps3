#include <stdlib.h>
#include <vector>

#include <objtype.h>
#include <ps3_donors.h>

cPs3Heredity *g_pPs3Heredity;

namespace
{

// Traits that are created after the first row still get a place, up to this number.
constexpr unsigned kSpareTraits = 64;

std::vector<short *> s_rows;
unsigned s_traits;    // highest number + 1
unsigned s_rowLength; // 0: there is no row yet
bool s_enabled = true;
bool s_lost;          // no memory for a row: somebody may depend on an object without one

} // namespace

void Ps3HeredityInit()
{
   if (!g_pPs3Heredity)
      g_pPs3Heredity = new cPs3Heredity;
}

void Ps3HeredityTerm()
{
   if (!g_pPs3Heredity)
      return;
   for (short *row : s_rows)
      free(row);
   s_rows.clear();
   s_rowLength = 0;
   delete g_pPs3Heredity;
   g_pPs3Heredity = NULL;
}

void Ps3HeredityReset()
{
   const sObjBounds &bounds = g_pPs3Heredity->Bounds();
   for (int obj = bounds.min; obj < bounds.max; ++obj)
   {
      sPs3Heredity &heredity = Ps3Heredity(obj);
      heredity.heirs = 0;
      for (short &parent : heredity.parents)
         parent = 0;
   }
   Ps3OwnersForget(OBJ_NULL, kPs3AllTraits);
}

void Ps3ParentsChanged(ObjID obj, const MetaPropLinks *links)
{
   short parents[kPs3Parents] = {};
   int count = 0;
   if (links)
      for (MetaPropLinks::cIter iter = links->Iter(); !iter.Done(); iter.Next())
      {
         if (count == kPs3Parents)
         {
            parents[kPs3Parents - 1] = kPs3MoreParents;
            break;
         }
         parents[count++] = (short)iter.Value().dest;
      }
   sPs3Heredity &heredity = Ps3Heredity(obj);
   for (int i = 0; i < kPs3Parents; ++i)
      heredity.parents[i] = parents[i];
   Ps3OwnersForget(obj, kPs3AllTraits);
}

void Ps3TraitAdded(unsigned trait)
{
   if (trait >= s_traits)
      s_traits = trait + 1;
}

void Ps3OwnersEnable(bool on)
{
   if (on != s_enabled)
      Ps3OwnersForget(OBJ_NULL, kPs3AllTraits);
   s_enabled = on;
}

short *Ps3OwnerEntry(ObjID obj, unsigned trait)
{
   if (!s_enabled)
      return NULL;
   sPs3Heredity &heredity = Ps3Heredity(obj);
   if (!heredity.owners)
   {
      if (!s_rowLength)
         s_rowLength = s_traits + kSpareTraits;
      short *row = (short *)malloc(s_rowLength * sizeof(short));
      if (!row)
      {
         s_lost = true;
         return NULL;
      }
      for (unsigned i = 0; i < s_rowLength; ++i)
         row[i] = kPs3OwnerUnknown;
      s_rows.push_back(row);
      heredity.owners = row;
   }
   return trait < s_rowLength ? heredity.owners + trait : NULL;
}

void Ps3OwnersForget(ObjID obj, unsigned trait)
{
   // Whoever asked through this object has created its row.
   if (obj != OBJ_NULL && !Ps3Heredity(obj).owners && !s_lost)
      return;
   if (trait == kPs3AllTraits)
   {
      for (short *row : s_rows)
         for (unsigned i = 0; i < s_rowLength; ++i)
            row[i] = kPs3OwnerUnknown;
   }
   else if (trait < s_rowLength)
      for (short *row : s_rows)
         row[trait] = kPs3OwnerUnknown;
}
