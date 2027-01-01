// How far a sound gets from room to room: the results of cRoomPropAgent::PropagateBF()
// (roompa.cpp) for the sounds of cPropSndInstHigh, only sooner.
//
// Every step of a creature is a sound, and each sound goes through all the rooms it reaches,
// opening by opening, to those who could hear it. The engine keeps a room as an object that
// points to other objects: to get from one opening to the next it read eight places all over
// the memory and searched a table for the door. Here all of that stands in one list.
#pragma once

struct sPs3SoundReach
{
   float max;           // no further than this
   short open1, open2;  // between these two rooms nothing is in the way (the sound of a door)
   bool creatures;      // they listen too, not only the player
};

extern int g_ps3Rooms;  // 0: the engine's own way

// The rooms of the level have changed, or who listens there.
void Ps3RoomsForget(void);
// A door keeps away this much of the sounds between two rooms, 0 to 1.
void Ps3RoomsBlock(int room1, int room2, float factor);
// So many sounds all over the level, compared with the engine's way.
void Ps3RoomsTest(int count);
