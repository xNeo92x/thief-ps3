#include <string.h>

#include <objtype.h>
#include <ps3_own.h>

#include <appagg.h>
#include <comtools.h>
#include <linkman.h>
#include <linkbase.h>
#include <lnkquery.h>
#include <propbase.h>
#include <propman.h>
#include <propstor.h>
#include <relation.h>

#include <ps3_base.h>

cObjArray<sPs3OwnValues> *g_pPs3OwnValues;
cObjArray<sPs3OwnLinks> *g_pPs3OwnLinks;
uint64_t g_ps3KnownRelations[kPs3OwnRelations / 64];
unsigned g_ps3LinksEntered;

namespace
{

uint64_t s_always[kPs3OwnProperties / 64];

template <class T>
void Forget(cObjArray<T> *table)
{
   if (table)
      for (ObjID obj = table->Bounds().min; obj < table->Bounds().max; ++obj)
         (*table)[obj] = T();
}

} // namespace

void Ps3OwnInit()
{
   if (!g_pPs3OwnValues)
      g_pPs3OwnValues = new cObjArray<sPs3OwnValues>;
   if (!g_pPs3OwnLinks)
      g_pPs3OwnLinks = new cObjArray<sPs3OwnLinks>;
}

void Ps3OwnTerm()
{
   delete g_pPs3OwnValues;
   delete g_pPs3OwnLinks;
   g_pPs3OwnValues = NULL;
   g_pPs3OwnLinks = NULL;
}

void Ps3OwnForgetValues()
{
   Forget(g_pPs3OwnValues);
}

void Ps3OwnForgetLinks()
{
   Forget(g_pPs3OwnLinks);
}

void Ps3RelationKnown(unsigned relation)
{
   if (relation < (unsigned)kPs3OwnRelations)
      g_ps3KnownRelations[relation / 64] |= 1ull << (relation % 64);
}

void Ps3TellAlways(unsigned property)
{
   if (property < (unsigned)kPs3OwnProperties)
      s_always[property / 64] |= 1ull << (property % 64);
}

bool Ps3IsToldAlways(unsigned property)
{
   return property >= (unsigned)kPs3OwnProperties || (s_always[property / 64] >> (property % 64) & 1);
}

// How often does the query find the link? With a relation: how many does it find that do not exist?
static unsigned Ps3Times(ILinkQuery *query, LinkID link, IRelation *relation = NULL)
{
   unsigned times = 0;
   for (; !query->Done(); query->Next())
      times += relation ? !relation->Get(query->ID(), NULL) : query->ID() == link;
   query->Release();
   return times;
}

void Ps3OwnCheck()
{
   if (!g_pPs3OwnValues || !g_pPs3OwnLinks)
      return;
   unsigned properties = 0, stores = 0, values = 0, bits = 0, missing = 0, highest = 0;
   {
      AutoAppIPtr(PropertyManager);
      sPropertyIter iter;
      pPropertyManager->BeginIter(&iter);
      while (IProperty *prop = pPropertyManager->NextIter(&iter))
      {
         const PropertyID id = prop->GetID();
         ++properties;
         highest = (unsigned)id > highest ? id : highest;
         sPropertyObjIter objects;
         ObjID obj;
         prop->IterStart(&objects);
         while (prop->IterNext(&objects, &obj))
         {
            ++values;
            if (!Ps3MayHaveValue(obj, id) && ++missing <= 10)
               Ps3Log("[own] %d has a %s\n", (int)obj, prop->Describe()->name);
         }
         prop->IterStop(&objects);
         // Every object is looked for in the engine's own table.
         IPropertyStore *store = NULL;
         prop->QueryInterface(IID_IPropertyStore, (void **)&store);
         for (obj = g_pPs3OwnValues->Bounds().min; obj < g_pPs3OwnValues->Bounds().max; ++obj)
         {
            sDatum value;
            // No object. The table of AmbientHacked finds it in its empty places.
            if (obj == OBJ_NULL)
               continue;
            if (Ps3MayHaveValue(obj, id))
               ++bits;
            else if (store && (store->Relevant(obj) || store->Get(obj, &value)) && ++missing <= 10)
               Ps3Log("[own] %d has a %s in the table\n", (int)obj, prop->Describe()->name);
         }
         stores += store != NULL;
         if (store)
            store->Release();
         prop->Release();
         Ps3WatchAlive();
      }
   }
   Ps3Log("[own] %u properties (%u with a table, highest number %u), %u values, %u bits: %u missing\n", properties,
      stores, highest, values, bits, missing);

   unsigned relations = 0, known = 0, links = 0, lost = 0, left = 0;
   missing = highest = 0;
   {
      AutoAppIPtr(LinkManager);
      sRelationIter iter;
      pLinkManager->IterStart(&iter);
      RelationID id;
      while (pLinkManager->IterNext(&iter, &id))
      {
         IRelation *relation = pLinkManager->GetRelation(id);
         ++relations;
         known += Ps3RelationIsKnown(id);
         highest = (unsigned)id > highest ? id : highest;
         ILinkQuery *query = relation->Query(LINKOBJ_WILDCARD, LINKOBJ_WILDCARD);
         for (; !query->Done(); query->Next())
         {
            sLink link;
            query->Link(&link);
            ++links;
            if ((!Ps3MayHaveLinkFrom(link.source, id) || !Ps3MayHaveLinkTo(link.dest, id)) && ++missing <= 10)
               Ps3Log("[own] %s from %d to %d\n", relation->Describe()->name, (int)link.source, (int)link.dest);
            // Whoever knows one of its ends, or both, has to find it, and only once.
            const LinkID number = query->ID();
            if ((Ps3Times(relation->Query(link.source, LINKOBJ_WILDCARD), number) != 1 ||
                   Ps3Times(relation->Query(LINKOBJ_WILDCARD, link.dest), number) != 1 ||
                   Ps3Times(relation->Query(link.source, link.dest), number) != 1) &&
               ++lost <= 10)
               Ps3Log("[own] %s from %d to %d is not found\n", relation->Describe()->name, (int)link.source,
                  (int)link.dest);
         }
         query->Release();
         // And nobody may find one that is gone.
         for (ObjID obj = g_pPs3OwnLinks->Bounds().min; obj < g_pPs3OwnLinks->Bounds().max; ++obj)
         {
            if (obj == OBJ_NULL || !Ps3RelationIsKnown(id))
               continue;
            left += Ps3Times(relation->Query(obj, LINKOBJ_WILDCARD), 0, relation);
            left += Ps3Times(relation->Query(LINKOBJ_WILDCARD, obj), 0, relation);
         }
         relation->Release();
         Ps3WatchAlive();
      }
      pLinkManager->IterStop(&iter);
   }
   Ps3Log("[own] %u kinds of links (%u known, highest number %u), %u links: %u missing, %u not found from their ends, "
          "%u found that are gone\n",
      relations, known, highest, links, missing, lost, left);
}
