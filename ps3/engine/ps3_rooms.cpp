#include <lg.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <ppu_intrinsics.h>
#include <tracy/Tracy.hpp>

#include <matrixs.h>
#include <roombase.h>
#include <rooms.h>
#include <room.h>
#include <rportal.h>
#include <roompa.h>
#include <psnd.h>
#include <playrobj.h>
#include <ps3_base.h>
#include <ps3_rooms.h>

// Must be last header
#include <dbmem.h>

extern int g_SndWatchHandle;

int g_ps3Rooms = 1;

namespace
{
struct sOpening  // between two rooms, seen from one of them
{
   float blocked;  // how much of a sound the door in it keeps away
   short room;     // the room behind it
   short there;    // its number in that room
};

struct sRoom
{
   sOpening *openings;
   float *distances;                   // from opening a to opening b: [a * count + b]
   const cDynArray<ObjID> *listeners;  // those who could hear something here
   int count;
};

sRoom *s_rooms;
sOpening *s_openings;
float *s_distances;
int s_count;

bool Build()
{
   int openings = 0, distances = 0, r, i, j;
   s_count = g_pRooms->GetNumRooms();
   for (r = 0; r < s_count; ++r)
   {
      const int n = g_pRooms->GetRoom(r)->GetNumPortals();
      openings += n;
      distances += n * n;
   }
   s_rooms = (sRoom *)memalign(128, s_count * sizeof(sRoom) + 128);
   s_openings = (sOpening *)memalign(128, openings * sizeof(sOpening) + 128);
   s_distances = (float *)memalign(128, distances * sizeof(float) + 128);
   if (!s_rooms || !s_openings || !s_distances)
   {
      Ps3RoomsForget();
      return false;
   }
   sOpening *opening = s_openings;
   float *distance = s_distances;
   for (r = 0; r < s_count; ++r)
   {
      const cRoom *from = g_pRooms->GetRoom(r);
      sRoom &room = s_rooms[r];
      room.openings = opening;
      room.distances = distance;
      room.listeners = &from->GetWatchList(g_SndWatchHandle);
      room.count = from->GetNumPortals();
      for (i = 0; i < room.count; ++i, ++opening)
      {
         const cRoomPortal *portal = from->GetPortal(i);
         opening->room = portal->GetFarRoom()->GetRoomID();
         opening->there = (short)portal->GetFarPortal()->GetIndex();
         opening->blocked = g_pPropSnd->GetBlockingFactor((short)r, opening->room);
         for (j = 0; j < room.count; ++j)
            *distance++ = from->GetPortalDist(j, i);
      }
   }
   Ps3Log("[rooms] %d rooms, %d openings, %d KB\n", s_count, openings,
          (int)((s_count * sizeof(sRoom) + openings * sizeof(sOpening) + distances * sizeof(float)) >> 10));
   return true;
}

// How far it is when a sound has gone through an opening, -1: it does not get there
inline float Through(const sOpening &opening, int room, float distance, const sPs3SoundReach &reach)
{
   if ((room != reach.open1 || opening.room != reach.open2) && (opening.room != reach.open1 || room != reach.open2))
   {
      if (distance > reach.max)
         return -1.0f;
      distance += (reach.max - distance) * opening.blocked;
   }
   return distance > reach.max ? -1.0f : distance;
}
}  // namespace

void Ps3RoomsForget(void)
{
   free(s_rooms);
   free(s_openings);
   free(s_distances);
   s_rooms = NULL;
   s_openings = NULL;
   s_distances = NULL;
}

void Ps3RoomsBlock(int room1, int room2, float factor)
{
   if (!s_rooms || room1 < 0 || room2 < 0 || room1 >= s_count || room2 >= s_count)
      return;
   int i;
   for (i = 0; i < s_rooms[room1].count; ++i)
      if (s_rooms[room1].openings[i].room == room2)
         s_rooms[room1].openings[i].blocked = factor;
   for (i = 0; i < s_rooms[room2].count; ++i)
      if (s_rooms[room2].openings[i].room == room1)
         s_rooms[room2].openings[i].blocked = factor;
}

// The steps are those of PropagateBF(), so the rooms come in the same order, and a room that can be
// reached in two ways gets the same two.
void cRoomPropAgent::PropagateSound(const mxs_vector &start, const cRoom *startRoom, const sPs3SoundReach &reach)
{
   ZoneScopedN("Sound: from room to room");
   if (!s_rooms && !Build())
   {
      PropagateBF(start, startRoom);
      return;
   }
   cBFRoomInfo *const info = m_BFRoomInfo;
   int i, k, only = -1;

   // Only the rooms of the last sound have to be cleared.
   if (m_NumReached < 0)
      memset(info, 0, sizeof(m_BFRoomInfo));
   else
      for (i = 0; i < m_NumReached; ++i)
         memset(&info[m_Reached[i]], 0, sizeof(cBFRoomInfo));

   // What means nothing to the creatures only has to get to the player.
   if (!reach.creatures)
   {
      const cRoom *player = PlayerObjectExists() ? g_pRooms->GetObjRoom(PlayerObject()) : NULL;
      if (!player)
      {
         m_NumReached = 0;
         return;
      }
      only = player->GetRoomID();
   }

   // The rooms still to be looked at, the nearest first
   int room = startRoom->GetRoomID(), last = room;
   info[room].Init(0.1f, -1, -1, -1, -1);
   m_Reached[0] = room;
   m_NumReached = 1;

   while (room != -1)
   {
      const sRoom &here = s_rooms[room];
      const float distance = info[room].GetDist();
      const int enter = info[room].GetPreviousPortal();

      if (distance <= reach.max)
      {
         if (here.listeners->Size() && (only < 0 || only == room))
         {
            const cRoom *listening = g_pRooms->GetRoom(room);
            const cRoomPortal *through = enter < 0 ? NULL : listening->GetPortal(enter);
            m_Funcs->EnterCallback(listening, through, through ? through->GetCenter() : start, distance);
            if (through && info[room].GetPreviousRoom2() >= 0)
            {
               info[room].SwitchPreviousRooms();
               m_Funcs->EnterCallback(listening, through, start, distance);
               info[room].SwitchPreviousRooms();
            }
         }
         if (only == room)
            return;
         const float *distances = here.distances + (enter < 0 ? 0 : enter * here.count);
         for (i = 0; i < here.count; ++i)
         {
            if (i == enter)
               continue;
            const sOpening &opening = here.openings[i];
            const float there =
               Through(opening, room,
                       enter < 0 ? mx_dist_vec(&g_pRooms->GetRoom(room)->GetPortal(i)->GetCenter(), &start) + 0.1f
                                 : distance + distances[i],
                       reach);
            if (!(there > 0))
               continue;

            cBFRoomInfo &next = info[opening.room];
            if (next.GetDist() > 0)
            {
               // A second way into a room counts if it is not much longer.
               if (next.GetDist() + 10.0 <= there)
                  continue;
               if (next.GetPreviousRoom2() < 0)
               {
                  next.SetPreviousRoom2(room);
                  next.SetPreviousPortal2(opening.there);
               }
               continue;
            }
            __dcbt(&s_rooms[opening.room]);
            next.Init(there, room, opening.there, -1, -1);
            m_Reached[m_NumReached++] = opening.room;

            for (k = last; k != -1 && info[k].GetDist() > there;)
               k = info[k].GetPrevActive();
            const int after = info[k].GetNextActive();
            info[k].SetNextActive(opening.room);
            next.SetPrevActive(k);
            if (after < 0)
               last = opening.room;
            else
            {
               next.SetNextActive(after);
               info[after].SetPrevActive(opening.room);
            }
         }
      }
      const int next = info[room].GetNextActive();
      if (next > 0)
         info[next].SetPrevActive(-1);
      info[room].SetNextActive(-1);
      room = next;
   }
}

////////////////////////////////////////////////////////////////////////////////

namespace
{
// Instead of cPropSndInstHigh: writes down who would hear a sound
class cListener : public cRoomPAFuncs
{
public:
   struct sHeard
   {
      int room, from;
      float distance;
   };
   sPs3SoundReach reach;
   sHeard heard[1024];
   int count;

   int EnterCallback(const cRoom *room, const cRoomPortal *, const mxs_vector &, mxs_real distance)
   {
      const ObjID *list;
      int size;
      if (distance > reach.max)
         return FALSE;
      room->GetObjList(&list, &size, g_SndWatchHandle);
      if (size && count < 1024 && (reach.creatures || room == g_pRooms->GetObjRoom(PlayerObject())))
      {
         heard[count].room = room->GetRoomID();
         heard[count].from = m_RoomPropAgent->GetRoomBrushInfo()[room->GetRoomID()].GetPreviousRoom();
         heard[count++].distance = distance;
      }
      return TRUE;
   }
   void ExitCallback(const cRoom *)
   {
   }
   // cPropSndInstHigh::PortalsCallback()
   mxs_real PortalsCallback(const cRoomPortal *, const cRoomPortal *exit, mxs_real distance)
   {
      const short room1 = exit->GetNearRoom()->GetRoomID(), room2 = exit->GetFarRoom()->GetRoomID();
      if ((room1 != reach.open1 || room2 != reach.open2) && (room2 != reach.open1 || room1 != reach.open2))
      {
         if (distance > reach.max)
            return -1.0;
         distance += (reach.max - distance) * g_pPropSnd->GetBlockingFactor(room1, room2);
      }
      return distance > reach.max ? -1.0 : distance;
   }
};
}  // namespace

void Ps3RoomsTest(int count)
{
   const int rooms = g_pRooms->GetNumRooms();
   if (!rooms)
      return;
   cRoomPropAgent *agents[2] = {new cRoomPropAgent, new cRoomPropAgent};
   cListener *listeners[2] = {new cListener, new cListener};
   unsigned long long ticks[2] = {0, 0};
   int different = 0, reached = 0, heard = 0, player = 0, blocked = 0, i, j, k;
   unsigned random = 1;
   for (i = 0; i < 2; ++i)
      agents[i]->SetFunctions(listeners[i]);
   for (k = 0; k < count; ++k)
   {
      random = random * 1103515245 + 12345;
      const cRoom *room = g_pRooms->GetRoom((random >> 16) % rooms);
      mxs_vector place = room->GetCenterPt();
      random = random * 1103515245 + 12345;
      place.x += (float)((random >> 16) % 100) * 0.05f;
      random = random * 1103515245 + 12345;
      listeners[0]->reach.max = 20.0f + (float)((random >> 16) % 250);
      listeners[0]->reach.open1 = listeners[0]->reach.open2 = -1;
      listeners[0]->reach.creatures = k % 3 != 0;
      if (k % 4 == 0 && room->GetNumPortals())
      {
         // As if it came from a door
         random = random * 1103515245 + 12345;
         listeners[0]->reach.open1 = room->GetRoomID();
         listeners[0]->reach.open2 = room->GetPortalFarRoom((random >> 16) % room->GetNumPortals())->GetRoomID();
      }
      listeners[1]->reach = listeners[0]->reach;
      listeners[0]->count = listeners[1]->count = 0;

      unsigned long long begin = Ps3Ticks();
      agents[0]->PropagateBF(place, room);
      unsigned long long end = Ps3Ticks();
      ticks[0] += end - begin;
      begin = Ps3Ticks();
      agents[1]->PropagateSound(place, room, listeners[1]->reach);
      ticks[1] += Ps3Ticks() - begin;

      const cBFRoomInfo *a = agents[0]->GetRoomBrushInfo(), *b = agents[1]->GetRoomBrushInfo();
      bool same = listeners[0]->count == listeners[1]->count;
      for (j = 0; same && j < listeners[0]->count; ++j)
         same = !memcmp(&listeners[0]->heard[j], &listeners[1]->heard[j], sizeof(listeners[0]->heard[j]));
      for (j = 0; j < rooms; ++j)
      {
         reached += a[j].GetDist() > 0;
         if (listeners[0]->reach.creatures &&
             (a[j].GetDist() != b[j].GetDist() || a[j].GetPreviousRoom() != b[j].GetPreviousRoom() ||
              a[j].GetPreviousRoom2() != b[j].GetPreviousRoom2() ||
              a[j].GetPreviousPortal() != b[j].GetPreviousPortal()))
            same = false;
      }
      if (listeners[0]->reach.creatures)
         heard += listeners[0]->count;
      else if (listeners[0]->count)
      {
         // Is it the same way?
         ++player;
         for (j = g_pRooms->GetObjRoom(PlayerObject())->GetRoomID(); j >= 0; j = a[j].GetPreviousRoom())
            if (a[j].GetPreviousRoom() != b[j].GetPreviousRoom() || a[j].GetPreviousPortal() != b[j].GetPreviousPortal())
               same = false;
      }
      if (!same && ++different <= 5)
         Ps3Log("[rooms] from room %d, %.0f feet: different\n", room->GetRoomID(), listeners[0]->reach.max);
      Ps3WatchAlive();
   }
   for (i = 0; s_rooms && i < s_count; ++i)
      for (j = 0; j < s_rooms[i].count; ++j)
         blocked += s_rooms[i].openings[j].blocked > 0;
   Ps3Log("[rooms] %d sounds, %d rooms and %.1f with listeners each, a third only for the player, %d got there, "
          "%d openings with closed doors: the engine %.3f ms, here %.3f ms each, %d different\n",
          count, reached / count, heard * 1.5 / count, player, blocked, Ps3TicksToMs(ticks[0]) / count,
          Ps3TicksToMs(ticks[1]) / count, different);
   for (i = 0; i < 2; ++i)
   {
      delete agents[i];
      delete listeners[i];
   }
}
