// The creatures' ways through a level: the results of aipthfnd.cpp and aipthloc.cpp, only sooner.
//
// A search looks at the cells of the floor one after the other, always at the
// one that promises the shortest way. The engine walks along its list of open
// cells to find it, several hundred cells far apart in memory, for each of the
// thousands that it looks at. Guards that cannot reach the player try it again
// in every frame.
#pragma once

#include <aipthtyp.h>

interface IAIPathfindControl;

enum
{
   kPs3PathsEngine,  // the engine's own search
   kPs3PathsNew,     // the one below
   kPs3PathsCompare  // both
};
extern int g_ps3Paths;

// Where there is no way, the engine also knows whether a door is to blame that
// the creature could not open (g_bPathfindControllerFailed). That takes a whole
// search, so those who want to know have to set this before.
extern BOOL g_ps3PathsDoors;

// How far a place is from a cell, squared (CellDistToPoint() in aipthfnd.cpp).
typedef float (*tPs3CellDistance)(tAIPathCellID cell, const mxs_vector *place, float enough);

// The search of AIPathfindInternal(), or with a distance that of
// AIPathfindNearInternal(). The way then stands in the cells from the end to
// the start, in bestNeighbor and linkFromNeighbor.
BOOL Ps3FindPath(tAIPathCellID start, tAIPathCellID end, const mxs_vector &place, tAIPathOkBits okBits,
                 IAIPathfindControl *control, tPs3CellDistance distance = NULL, float nearEnough = 0.0f);
// Looks whether that comes to the same result as the engine just has, which took so long.
void Ps3CheckPath(BOOL found, unsigned long long ticks, tAIPathCellID start, tAIPathCellID end,
                  const mxs_vector &place, tAIPathOkBits okBits, IAIPathfindControl *control,
                  tPs3CellDistance distance = NULL, float nearEnough = 0.0f);

// The results of AIFindCloseCells() and AIFindClosestOfCloseCells(), and of
// AIFindClosestCellExhaustive(), from a map of the level instead of all its cells.
tAIPathCellID Ps3FindCloseCell(const mxs_vector &place);
tAIPathCellID Ps3FindCellBelow(const mxs_vector &place);
void Ps3CheckCell(tAIPathCellID engines, tAIPathCellID ours, const mxs_vector &place);

// The cells have changed, other than by moving along with an elevator.
void Ps3PathsChanged();

// What has been done since the last call.
void Ps3PathsPrint();
// So many searches between places all over the level, compared.
void Ps3PathsTest(int count);
