#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <vector>

#include <lg.h>

#include <objtype.h>
#include <aitype.h>
#include <ai.h>
#include <aidist.h>
#include <aiman.h>
#include <aipath.h>
#include <aipathdb.h>
#include <aipthloc.h>
#include <rpaths.h>

#include <ps3_base.h>
#include <ps3_numbers.h>
#include <ps3_paths.h>

extern BOOL g_bPathfindControllerFailed;

int g_ps3Paths = kPs3PathsNew;
BOOL g_ps3PathsDoors = FALSE;

namespace
{

// ---- The search ----

constexpr unsigned kCostLimit = 10000; // MAX_PATH_COST
constexpr int kMostLinks = 255;        // of a cell
constexpr int kBefore = 8, kBehind = 40; // see ps3_numbers.h

// The cells to look at, in the order of the engine's list, which decides between
// cells that promise the same: those that a cell leads to take its place.
struct
{
   unsigned short *costs = NULL; // the way to the cell and, as the crow flies, from there
   unsigned short *cells = NULL;
   unsigned char *listed = NULL; // for each cell of the level
   unsigned size = 0;            // of the level
} s_open;

// The doors that a search has come to.
struct sDoor
{
   ObjID door;
   bool open; // to this creature
};
std::vector<sDoor> s_doors;

// From where one gets to a cell: the links that lead there.
struct
{
   unsigned links = 0;               // of the level. 0: there is no list
   std::vector<unsigned> first;      // for each cell where its links start, and the end
   std::vector<unsigned short> link;
   std::vector<unsigned short> from; // the cell where the link starts
} s_back;

struct
{
   unsigned searches, found, looked, hopeless;
   int longest;
   unsigned long long ticks, engineTicks;
   unsigned cells, squares;          // searches for a cell, cells tested
   unsigned compared, comparedCells, wrong;
} s_done;

bool Prepare()
{
   const unsigned size = g_AIPathDB.m_nCells + 1;
   if (size == s_open.size)
      return true;
   if (size > 0xffff)
      return false;
   free(s_open.costs ? s_open.costs - kBefore : NULL);
   free(s_open.cells ? s_open.cells - kBefore : NULL);
   free(s_open.listed);
   const size_t bytes = (kBefore + size + kMostLinks + kBehind) * sizeof(unsigned short);
   s_open.costs = (unsigned short *)memalign(16, bytes);
   s_open.cells = (unsigned short *)memalign(16, bytes);
   s_open.listed = (unsigned char *)calloc(size, 1);
   s_open.size = size;
   if (!s_open.costs || !s_open.cells || !s_open.listed)
   {
      free(s_open.costs);
      free(s_open.cells);
      free(s_open.listed);
      s_open.costs = s_open.cells = NULL;
      s_open.listed = NULL;
      s_open.size = 0;
      return false;
   }
   memset(s_open.costs, 0xff, bytes);
   memset(s_open.cells, 0, bytes);
   s_open.costs += kBefore;
   s_open.cells += kBefore;
   return true;
}

bool CanPassDoor(tAIPathCellID cell, IAIPathfindControl *control)
{
   const ObjID door = g_AIPathDB.GetCellDoor(cell);
   if (door == OBJ_NULL)
      return true;
   for (const sDoor &known : s_doors)
      if (known.door == door)
         return known.open;
   const bool open = control->CanPassDoor(door) != FALSE;
   s_doors.push_back({door, open});
   return open;
}

// AICanUseLink()
inline bool CanUse(tAIPathCellID from, const sAIPathCellLink &link, unsigned flags, unsigned okBits,
                   IAIPathfindControl *control)
{
   const unsigned bits = link.okBits;
   if (flags & (kAIPF_Unpathable | kAIPF_BlockingOBB))
      return false;
   if (control)
   {
      if ((flags & kAIPF_BelowDoor) && !CanPassDoor(link.dest, control))
      {
         g_bPathfindControllerFailed = TRUE;
         return false;
      }
      if ((bits & kAIOK_App1) && !control->AppCanPass1(from, link.dest))
         return false;
      if ((bits & kAIOK_App2) && !control->AppCanPass2(from, link.dest))
         return false;
   }
   if ((okBits & kAIOK_SmallCreature) && !(bits & kAIOK_SmallCreature))
      return false;
   if (!okBits)
      return true;
   if ((bits & kConditionMask) && !(bits & okBits & kConditionMask))
      return false;
   return (bits & okBits & ~kConditionMask) != 0;
}

void MakeBack()
{
   const unsigned cells = g_AIPathDB.m_nCells, links = g_AIPathDB.m_nLinks;
   s_back.first.assign(cells + 2, 0);
   s_back.link.assign(links, 0);
   s_back.from.assign(links, 0);
   // First how many links lead to each cell, then which ones.
   for (int pass = 0; pass < 2; pass++)
   {
      for (unsigned cell = 1; cell <= cells; cell++)
      {
         const unsigned first = g_AIPathDB.m_Cells[cell].firstCell;
         for (unsigned i = first; i < first + g_AIPathDB.m_Cells[cell].cellCount; i++)
         {
            unsigned &at = s_back.first[g_AIPathDB.m_Links[i].dest + (pass ? 0 : 1)];
            if (pass)
            {
               s_back.link[at] = i;
               s_back.from[at] = cell;
            }
            at++;
         }
      }
      if (!pass)
         for (unsigned cell = 1; cell <= cells + 1; cell++)
            s_back.first[cell] += s_back.first[cell - 1];
   }
   // Each start has moved to where the next one was.
   for (unsigned cell = cells + 1; cell; cell--)
      s_back.first[cell] = s_back.first[cell - 1];
   s_back.first[0] = 0;
   s_back.links = links;
}

// False: there is no way to the end. If the player stands where only a few cells
// lead to, or none, that is clear after some steps back from there. The search
// would have to look at every place that the creature can get to.
bool MayBeReached(tAIPathCellID start, tAIPathCellID end, const mxs_vector &place, tAIPathOkBits okBits,
                  IAIPathfindControl *control, tPs3CellDistance distance, float nearEnough)
{
   constexpr int kMost = 256;
   if (s_back.links != g_AIPathDB.m_nLinks)
      MakeBack();
   const sAIPathCell *const level = g_AIPathDB.m_Cells.AsPointer();
   const sAIPathCellLink *const links = g_AIPathDB.m_Links.AsPointer();
   const BOOL refused = g_bPathfindControllerFailed;
   unsigned short cells[kMost];
   int count = 1;
   bool maybe = start == end;
   cells[0] = end;
   s_open.listed[end] = 1;
   for (int i = 0; i < count && !maybe; i++)
   {
      const unsigned to = cells[i];
      if (!g_pAIRoomDB->IsCellValid(to))
         continue;
      const unsigned ok = okBits | (distance && to == end ? kAIOKCOND_HighStrike : 0);
      for (unsigned j = s_back.first[to]; j < s_back.first[to + 1] && !maybe; j++)
      {
         const unsigned from = s_back.from[j];
         if (s_open.listed[from] || !CanUse(from, links[s_back.link[j]], level[to].pathFlags, ok, control))
            continue;
         if (distance && to == end && !(distance(from, &place, nearEnough) < nearEnough))
            continue;
         maybe = from == start || count == kMost;
         if (!maybe)
         {
            s_open.listed[from] = 1;
            cells[count++] = from;
         }
      }
   }
   for (int i = 0; i < count; i++)
      s_open.listed[cells[i]] = 0;
   if (maybe)
      g_bPathfindControllerFailed = refused;
   return maybe;
}

inline unsigned short Promise(unsigned cost, const sAIPathCell &cell, const mxs_vector &place)
{
   const unsigned all = cost + (ulong)AIDistance(cell.center, place);
   return all < 0xffff ? all : 0xffff;
}

} // namespace

BOOL Ps3FindPath(tAIPathCellID start, tAIPathCellID end, const mxs_vector &place, tAIPathOkBits okBits,
                 IAIPathfindControl *control, tPs3CellDistance distance, float nearEnough)
{
   if (!Prepare())
      return FALSE;
   const unsigned long long before = Ps3Ticks();
   sAIPathCell *const level = g_AIPathDB.m_Cells.AsPointer();
   const sAIPathCellLink *const links = g_AIPathDB.m_Links.AsPointer();
   ushort *const best = g_AIPathDB.m_BestCostToReach.AsPointer(); // the shortest way to each cell
   unsigned short *const costs = s_open.costs, *const cells = s_open.cells;
   unsigned char *const listed = s_open.listed;
   int count = 1, longest = 1;
   unsigned looked = 0;
   BOOL found = FALSE;

   s_doors.clear();
   if (!g_ps3PathsDoors && !MayBeReached(start, end, place, okBits, control, distance, nearEnough))
   {
      s_done.searches++;
      s_done.hopeless++;
      s_done.ticks += Ps3Ticks() - before;
      return FALSE;
   }
   memset(best, 0xff, s_open.size * sizeof(best[0]));
   best[start] = 0;
   level[start].bestNeighbor = 0;
   level[start].linkFromNeighbor = 0;
   costs[0] = Promise(0, level[start], place);
   cells[0] = start;

   while (count)
   {
      const int at = Ps3FirstSmallest(costs, count);
      const unsigned from = cells[at];
      if (costs[at] >= kCostLimit)
         break;
      if (from == end)
      {
         found = TRUE;
         break;
      }
      unsigned short newCosts[kMostLinks], newCells[kMostLinks];
      int added = 0;
      const unsigned soFar = best[from], first = level[from].firstCell, last = first + level[from].cellCount;
      for (unsigned i = first; i < last; i++)
      {
         const unsigned next = links[i].dest, cost = soFar + links[i].cost;
         // A door that the creature cannot open counts at the start, too.
         const bool nearer = cost < best[next];
         if (!nearer && next != start)
            continue;
         const unsigned ok = okBits | (distance && next == end ? kAIOKCOND_HighStrike : 0);
         if (!CanUse(from, links[i], level[next].pathFlags, ok, control) || !nearer ||
             !g_pAIRoomDB->IsCellValid(next))
            continue;
         if (distance && next == end && !(distance(from, &place, nearEnough) < nearEnough))
            continue;
         best[next] = (ushort)cost;
         level[next].bestNeighbor = from;
         level[next].linkFromNeighbor = i;
         const unsigned short promise = Promise((ushort)cost, level[next], place);
         if (!listed[next])
         {
            listed[next] = 1;
            newCosts[added] = promise;
            newCells[added++] = next;
            continue;
         }
         int j;
         for (j = 0; j < added && newCells[j] != next; j++)
            ;
         if (j < added)
            newCosts[j] = promise;
         else
            costs[Ps3FindNumber(cells, count, next)] = promise;
      }
      // The engine puts each of them right behind the cell and then takes the cell away.
      listed[from] = 0;
      if (added != 1)
      {
         Ps3MoveNumbers(costs, at + 1, count, added - 1);
         Ps3MoveNumbers(cells, at + 1, count, added - 1);
         if (!added && at + 1 == count)
            costs[at] = 0xffff;
      }
      for (int i = 0; i < added; i++)
      {
         costs[at + i] = newCosts[added - 1 - i];
         cells[at + i] = newCells[added - 1 - i];
      }
      count += added - 1;
      if (count > longest)
         longest = count;
      looked++;
   }

   for (int i = 0; i < count; i++)
   {
      costs[i] = 0xffff;
      listed[cells[i]] = 0;
   }
   s_done.searches++;
   s_done.found += found;
   s_done.looked += looked;
   if (longest > s_done.longest)
      s_done.longest = longest;
   s_done.ticks += Ps3Ticks() - before;
   return found;
}

// ---- Which cell is below a place ----

namespace
{

// The level from above, in squares, and for each square the cells that a place in
// it can be in, in ascending order.
struct
{
   unsigned cells = 0, vertices = 0;   // of the level. 0: there is no map
   float left, bottom, size;
   int columns, rows;
   std::vector<unsigned> first;        // for each square where its cells start, and the end
   std::vector<unsigned short> inside;
   std::vector<unsigned short> always; // cells that move or have no proper shape
} s_map;

struct sArea
{
   double left = 1e9, right = -1e9, bottom = 1e9, top = -1e9;
};

// Where IsPtInCellXYPlane() can say yes: at the inner side of all edges, with
// its tolerance and some more for rounding.
sArea AreaOf(const sAIPathCell &cell)
{
   constexpr int kMost = 64;
   struct sPoint { double x, y; } shape[kMost * 2], cut[kMost * 2];
   sArea area;
   if (cell.vertexCount > kMost - 8)
   {
      area.left = area.bottom = -1e9;
      area.right = area.top = 1e9;
      return area;
   }
   int corners = 4;
   shape[0] = {-3e4, -3e4};
   shape[1] = {-3e4, 3e4};
   shape[2] = {3e4, 3e4};
   shape[3] = {3e4, -3e4};
   for (int i = 0; i < cell.vertexCount && corners; i++)
   {
      const mxs_vector &a = g_AIPathDB.m_Vertices[g_AIPathDB.m_CellVertices[cell.firstVertex + i].id].pt;
      const mxs_vector &b =
         g_AIPathDB.m_Vertices[g_AIPathDB.m_CellVertices[cell.firstVertex + (i + 1) % cell.vertexCount].id].pt;
      const double x = (double)b.x - a.x, y = (double)b.y - a.y;
      const double slack = 1e-5 + 0.02 * (fabs(x) + fabs(y));
      int n = 0;
      for (int j = 0; j < corners; j++)
      {
         const sPoint &p = shape[j], &q = shape[(j + 1) % corners];
         const double atP = y * (p.x - a.x) - x * (p.y - a.y) + slack;
         const double atQ = y * (q.x - a.x) - x * (q.y - a.y) + slack;
         if (atP >= 0)
            cut[n++] = p;
         if ((atP < 0) != (atQ < 0))
         {
            const double part = atP / (atP - atQ);
            cut[n++] = {p.x + (q.x - p.x) * part, p.y + (q.y - p.y) * part};
         }
      }
      memcpy(shape, cut, n * sizeof(shape[0]));
      corners = n;
   }
   for (int i = 0; i < corners; i++)
   {
      if (shape[i].x < area.left)
         area.left = shape[i].x;
      if (shape[i].x > area.right)
         area.right = shape[i].x;
      if (shape[i].y < area.bottom)
         area.bottom = shape[i].y;
      if (shape[i].y > area.top)
         area.top = shape[i].y;
   }
   area.left -= 0.01;
   area.right += 0.01;
   area.bottom -= 0.01;
   area.top += 0.01;
   return area;
}

void MakeMap()
{
   constexpr float kSquare = 8.0f;
   constexpr int kMostSquares = 256; // in a row
   const unsigned long long before = Ps3Ticks();
   const unsigned cells = g_AIPathDB.m_nCells;
   std::vector<sArea> areas(cells + 1);
   std::vector<bool> moves(g_AIPathDB.m_nVertices + 1);
   sArea all;

   s_map.always.clear();
   for (int i = 0; i < g_AIPathDB.m_MovableCells.Size(); i++)
   {
      const sAIPathCell &cell = g_AIPathDB.m_Cells[g_AIPathDB.m_MovableCells[i].cellID];
      for (int j = 0; j < cell.vertexCount; j++)
         moves[g_AIPathDB.m_CellVertices[cell.firstVertex + j].id] = true;
   }
   for (unsigned i = 1; i <= cells; i++)
   {
      const sAIPathCell &cell = g_AIPathDB.m_Cells[i];
      bool always = false;
      for (int j = 0; j < cell.vertexCount; j++)
         always |= moves[g_AIPathDB.m_CellVertices[cell.firstVertex + j].id];
      areas[i] = AreaOf(cell);
      always |= areas[i].right - areas[i].left > 1000 || areas[i].top - areas[i].bottom > 1000;
      if (always)
      {
         s_map.always.push_back(i);
         areas[i] = sArea();
         continue;
      }
      if (areas[i].right < areas[i].left)
         continue; // nothing is in it
      if (areas[i].left < all.left)
         all.left = areas[i].left;
      if (areas[i].right > all.right)
         all.right = areas[i].right;
      if (areas[i].bottom < all.bottom)
         all.bottom = areas[i].bottom;
      if (areas[i].top > all.top)
         all.top = areas[i].top;
   }
   s_map.size = kSquare;
   s_map.columns = s_map.rows = 0;
   s_map.left = s_map.bottom = 0.0f;
   if (all.right > all.left)
   {
      const double most = all.right - all.left > all.top - all.bottom ? all.right - all.left : all.top - all.bottom;
      if (most / kSquare > kMostSquares - 2)
         s_map.size = (float)(most / (kMostSquares - 2));
      s_map.left = (float)(all.left - 1);
      s_map.bottom = (float)(all.bottom - 1);
      s_map.columns = (int)((all.right - s_map.left) / s_map.size) + 1;
      s_map.rows = (int)((all.top - s_map.bottom) / s_map.size) + 1;
   }
   // First how many cells each square has, then which ones.
   const int squares = s_map.columns * s_map.rows;
   s_map.first.assign(squares + 1, 0);
   for (int pass = 0; pass < 2; pass++)
   {
      for (unsigned i = 1; i <= cells; i++)
      {
         const sArea &area = areas[i];
         if (area.right < area.left)
            continue;
         const int right = (int)((area.right - s_map.left) / s_map.size);
         const int top = (int)((area.top - s_map.bottom) / s_map.size);
         for (int y = (int)((area.bottom - s_map.bottom) / s_map.size); y <= top; y++)
            for (int x = (int)((area.left - s_map.left) / s_map.size); x <= right; x++)
            {
               unsigned &at = s_map.first[y * s_map.columns + x];
               if (pass)
                  s_map.inside[at] = i;
               at++;
            }
      }
      // The sums: where each square starts. The second pass moves that to where it ends.
      unsigned sum = 0;
      for (int i = 0; i <= squares; i++)
      {
         const unsigned n = s_map.first[i];
         if (pass)
         {
            s_map.first[i] = sum;
            sum = n;
         }
         else
         {
            s_map.first[i] = sum;
            sum += n;
         }
      }
      if (!pass)
         s_map.inside.assign(sum, 0);
   }
   s_map.cells = cells;
   s_map.vertices = g_AIPathDB.m_nVertices;
   Ps3Log("[paths] %u cells, %u links, map of %d by %d squares with %u cells, %u always tested: %.1f ms\n", cells,
          g_AIPathDB.m_nLinks, s_map.columns, s_map.rows, (unsigned)s_map.inside.size(),
          (unsigned)s_map.always.size(), Ps3TicksToMs(Ps3Ticks() - before));
}

constexpr float kCloseZ = 8.0f, kCloseXY = 20.0f; // as in aipthloc.cpp

tAIPathCellID FindBelow(const mxs_vector &place, const mxs_vector *around)
{
   if (s_map.cells != g_AIPathDB.m_nCells || s_map.vertices != g_AIPathDB.m_nVertices)
      MakeMap();
   const unsigned short *inside = NULL, *insideEnd = NULL;
   const float column = (place.x - s_map.left) / s_map.size, row = (place.y - s_map.bottom) / s_map.size;
   if (column >= 0 && row >= 0 && column < s_map.columns && row < s_map.rows)
   {
      const int square = (int)row * s_map.columns + (int)column;
      inside = s_map.inside.data() + s_map.first[square];
      insideEnd = s_map.inside.data() + s_map.first[square + 1];
   }
   const unsigned short *always = s_map.always.data(), *const alwaysEnd = always + s_map.always.size();
   float highest = -10000.0f;
   tAIPathCellID match = 0;
   while (inside < insideEnd || always < alwaysEnd)
   {
      const tAIPathCellID id =
         always == alwaysEnd || (inside < insideEnd && *inside < *always) ? *inside++ : *always++;
      const sAIPathCell *const cell = g_AIPathDB.GetCell(id);
      if (around && (aflt(kCloseXY, around->x - cell->center.x) || aflt(kCloseXY, around->y - cell->center.y) ||
                     aflt(kCloseZ, around->z - cell->center.z)))
         continue;
      s_done.squares++;
      if (!g_pAIRoomDB->IsCellValid(id) || !IsPtInCellXYPlane(place, cell))
         continue;
      const float z = g_AIPathDB.GetZAtXY(cell, place);
      if (aflt(place.z - z, kAIEpsilon))
         return id;
      if (place.z > z && z > highest)
      {
         match = id;
         highest = z;
      }
   }
   return match;
}

} // namespace

tAIPathCellID Ps3FindCloseCell(const mxs_vector &place)
{
   s_done.cells++;
   tAIPathCellID cell = FindBelow(place, &place);
   // There are gaps at ramps and the like: a little beside it.
   constexpr float kStep = 0.5f;
   mxs_vector beside = place;
   if (!cell)
   {
      beside.x += kStep;
      cell = FindBelow(beside, &place);
   }
   if (!cell)
   {
      beside.x -= 2 * kStep;
      cell = FindBelow(beside, &place);
   }
   if (!cell)
   {
      beside.x += kStep;
      beside.y += kStep;
      cell = FindBelow(beside, &place);
   }
   if (!cell)
   {
      beside.y -= 2 * kStep;
      cell = FindBelow(beside, &place);
   }
   return cell;
}

tAIPathCellID Ps3FindCellBelow(const mxs_vector &place)
{
   s_done.cells++;
   return FindBelow(place, NULL);
}

void Ps3PathsChanged()
{
   s_map.cells = 0;
   s_back.links = 0;
}

// ---- Tests ----

namespace
{

struct sStep
{
   tAIPathCellID cell;
   tAIPathCell2CellLinkID link;
};

void GetSteps(std::vector<sStep> &steps, BOOL found, tAIPathCellID start, tAIPathCellID end)
{
   steps.clear();
   for (tAIPathCellID cell = end; found && cell != start && steps.size() < 65536;)
   {
      const sAIPathCell &at = g_AIPathDB.m_Cells[cell];
      steps.push_back({at.bestNeighbor, at.linkFromNeighbor});
      cell = at.bestNeighbor;
   }
}

} // namespace

void Ps3CheckPath(BOOL found, unsigned long long ticks, tAIPathCellID start, tAIPathCellID end,
                  const mxs_vector &place, tAIPathOkBits okBits, IAIPathfindControl *control,
                  tPs3CellDistance distance, float nearEnough)
{
   if (g_ps3Paths != kPs3PathsCompare)
      return;
   static std::vector<sStep> engines, ours;
   const BOOL refused = g_bPathfindControllerFailed;
   const unsigned cost = g_AIPathDB.m_BestCostToReach[end];
   GetSteps(engines, found, start, end);
   g_bPathfindControllerFailed = FALSE;
   const BOOL again = Ps3FindPath(start, end, place, okBits, control, distance, nearEnough);
   GetSteps(ours, again, start, end);
   s_done.compared++;
   s_done.engineTicks += ticks;
   if (found == again && engines.size() == ours.size() &&
       !memcmp(engines.data(), ours.data(), ours.size() * sizeof(ours[0])) &&
       (found || !g_ps3PathsDoors || refused == g_bPathfindControllerFailed))
      return;
   if (s_done.wrong++ >= 10)
      return;
   printf("[paths] DIFFERENT: %u to %u, bits %x%s: %s, %u steps, cost %u, doors %d, and %s, %u steps, cost %u, doors %d\n",
          start, end, okBits, distance ? ", near" : "", found ? "found" : "none", (unsigned)engines.size(), cost,
          refused, again ? "found" : "none", (unsigned)ours.size(), g_AIPathDB.m_BestCostToReach[end],
          g_bPathfindControllerFailed);
   // Where they part, from the start.
   for (size_t i = engines.size(), j = ours.size(); i && j; i--, j--)
      if (engines[i - 1].cell != ours[j - 1].cell || engines[i - 1].link != ours[j - 1].link)
      {
         printf("[paths]    step %u: cell %u link %u, cell %u link %u\n", (unsigned)(engines.size() - i),
                engines[i - 1].cell, engines[i - 1].link, ours[j - 1].cell, ours[j - 1].link);
         break;
      }
}

void Ps3CheckCell(tAIPathCellID engines, tAIPathCellID ours, const mxs_vector &place)
{
   s_done.comparedCells++;
   if (engines != ours && s_done.wrong++ < 10)
      printf("[paths] DIFFERENT: cell %u and %u at %.2f %.2f %.2f\n", engines, ours, place.x, place.y, place.z);
}

void Ps3PathsPrint()
{
   const unsigned n = s_done.searches ? s_done.searches : 1, k = s_done.cells ? s_done.cells : 1;
   printf("[paths] %u searches, %u found, %u without hope, %u cells each, %d in the list at most, %.3f ms each\n",
          s_done.searches, s_done.found, s_done.hopeless, s_done.looked / n, s_done.longest,
          Ps3TicksToMs(s_done.ticks) / n);
   printf("[paths] %u cells looked for, %.1f tested each\n", s_done.cells, (float)s_done.squares / k);
   if (s_done.compared || s_done.comparedCells)
      printf("[paths] compared: %u searches, the engine's took %.3f ms each, %u cells, %u different\n",
             s_done.compared, Ps3TicksToMs(s_done.engineTicks) / (s_done.compared ? s_done.compared : 1),
             s_done.comparedCells, s_done.wrong);
   memset(&s_done, 0, sizeof(s_done));
}

void Ps3PathsTest(int count)
{
   static const tAIPathOkBits kinds[] = {kAIOK_Walk, kAIOK_Walk | kAIOKCOND_Stressed, kAIOK_Walk | kAIOK_Swim,
                                         kAIOK_SmallCreature, kAIOK_Walk | kAIOK_Fly};
   std::vector<IAIPathfindControl *> controls;
   const unsigned cells = g_AIPathDB.m_nCells;
   const int mode = g_ps3Paths;
   unsigned seed = 1;
   if (!g_fAIPathFindInited || !cells)
      return;
   const cAIArray &creatures = g_pAIManager->AccessAIs();
   for (int i = 0; i < creatures.Size(); i++)
      if (creatures[i] && creatures[i]->AccessPathfinder())
         controls.push_back(creatures[i]->AccessPathfinder()->AccessControl());
   g_ps3Paths = kPs3PathsCompare;
   for (int i = 0; i < count; i++)
   {
      g_ps3PathsDoors = i & 1;
      unsigned numbers[6];
      for (unsigned &number : numbers)
         number = (seed = seed * 1103515245u + 12345u) >> 8;
      const tAIPathCellID from = 1 + numbers[0] % cells, to = 1 + numbers[1] % cells;
      IAIPathfindControl *const control =
         controls.empty() || numbers[2] % 8 == 0 ? NULL : controls[numbers[2] % controls.size()];
      const tAIPathOkBits bits = kinds[numbers[3] % 16 < 11 ? numbers[3] % 2 : numbers[3] % 5];
      const mxs_vector start = g_AIPathDB.GetCenter(from);
      mxs_vector end = g_AIPathDB.GetCenter(to);
      IAIPath *path;
      if (numbers[4] % 3)
         path = AIPathfind(start, from, end, to, bits, control);
      else
      {
         end.x += (int)(numbers[5] % 41 - 20) * 0.1f;
         path = AIPathfindNear(start, from, end, 2.0f + numbers[5] % 7, to, bits, control);
      }
      if (path)
         path->Release();
      // And places anywhere in the level, some of them in walls.
      mxs_vector place = g_AIPathDB.GetCenter(to);
      place.x += (int)(numbers[2] % 2001 - 1000) * 0.02f;
      place.y += (int)(numbers[3] % 2001 - 1000) * 0.02f;
      place.z += (int)(numbers[4] % 201 - 50) * 0.1f;
      AIFindClosestCell(place, 0);
      Ps3WatchAlive();
   }
   g_ps3Paths = mode;
   g_ps3PathsDoors = FALSE;
}
