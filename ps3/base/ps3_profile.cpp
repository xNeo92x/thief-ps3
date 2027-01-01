#include "ps3_profile.h"

#include "ps3_base.h"

#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <vector>

namespace
{

constexpr int kNodes = 4096;
constexpr int kDepth = 64;
constexpr const char *kFrameZone = "Engine frame";

// A zone below another one. Node 0 is the root, and no node's child.
struct sNode
{
   const char *key;  // the caller's string
   char name[40];
   int parent, child, next;
   int last;         // the child found last: the next one is mostly behind it
   uint32_t calls, frameCalls, worstCalls;
   uint64_t ticks;
   uint32_t frameTicks, worstTicks;
   float usual;      // ms per frame outside of its children, over the last frames
};

sNode s_nodes[kNodes];
int s_count = 1;

int s_stack[kDepth];
uint64_t s_start[kDepth];
int s_depth;
uintptr_t s_thread;

uint32_t s_frames, s_worst;
uint32_t s_slower[4]; // frames longer than 8, 12, 16.7 and 33.3 ms
uint64_t s_printAt;
float s_threshold;

float s_hitch;      // frames longer than this get a line in the log. 0: none
int s_hitchLines;
int s_hitchWarm;    // frames until it is known what is usual
uint32_t s_inside[kNodes];

// The memory that the engine's thread asks for and gives back.
constexpr uint32_t kSizes[] = {32, 64, 128, 256, 1024, ~0u};
constexpr int kSizeCount = sizeof(kSizes) / sizeof(kSizes[0]);
struct
{
   uint32_t size[kSizeCount]; // how many, up to each of these sizes
   uint32_t freed;
   uint64_t ticks;
} s_memory;

sPs3Counter *s_counters;

uintptr_t CurrentThread()
{
   register uintptr_t thread __asm__("r13");
   __asm__("" : "=r"(thread));
   return thread;
}

int FindChild(int parent, const char *name)
{
   sNode &above = s_nodes[parent];
   const int first = above.last ? s_nodes[above.last].next : above.child;
   for (int i = first; i; i = s_nodes[i].next)
      if (s_nodes[i].key == name)
         return above.last = i;
   int end = 0;
   for (int i = above.child; i; end = i, i = s_nodes[i].next)
      if (s_nodes[i].key == name)
         return above.last = i;
   for (int i = above.child; i; i = s_nodes[i].next)
      if (!strncmp(s_nodes[i].name, name, sizeof(s_nodes[i].name) - 1))
      {
         s_nodes[i].key = name;
         return above.last = i;
      }
   if (s_count == kNodes)
   {
      static bool told;
      if (!told)
         Ps3Log("[zone] no room for more than %d parts, the rest counts for what it is in\n", kNodes);
      told = true;
      return 0;
   }
   const int index = s_count++;
   sNode &node = s_nodes[index];
   node.key = name;
   snprintf(node.name, sizeof(node.name), "%s", name);
   node.parent = parent;
   (end ? s_nodes[end].next : above.child) = index;
   return above.last = index;
}

void Reset()
{
   for (int i = 0; i < s_count; ++i)
   {
      sNode &node = s_nodes[i];
      node.calls = node.frameCalls = node.worstCalls = 0;
      node.ticks = 0;
      node.frameTicks = node.worstTicks = 0;
   }
   s_frames = s_worst = 0;
   memset(s_slower, 0, sizeof(s_slower));
   memset(&s_memory, 0, sizeof(s_memory));
   for (sPs3Counter *counter = s_counters; counter; counter = counter->next)
      counter->calls = counter->ticks = 0;
}

void PrintNode(int index, int depth)
{
   const sNode &node = s_nodes[index];
   const float mean = Ps3TicksToMs(node.ticks) / s_frames;
   const float worst = Ps3TicksToMs(node.worstTicks);
   if (mean < s_threshold && worst < s_threshold * 10.0f)
      return;
   std::vector<int> children;
   uint64_t inside = 0;
   uint32_t insideWorst = 0;
   for (int i = node.child; i; i = s_nodes[i].next)
   {
      children.push_back(i);
      inside += s_nodes[i].ticks;
      insideWorst += s_nodes[i].worstTicks;
   }
   Ps3Log("[zone] %7.3f %7.1fx | %7.3f %4ux | %*s%s\n", mean, (float)node.calls / s_frames, worst,
      (unsigned)node.worstCalls, depth * 2, "", node.name);
   if (children.empty())
      return;
   std::sort(children.begin(), children.end(), [](int a, int b) { return s_nodes[a].ticks > s_nodes[b].ticks; });
   for (int i : children)
      PrintNode(i, depth + 1);
   const float self = Ps3TicksToMs(node.ticks - std::min(node.ticks, inside)) / s_frames;
   const float selfWorst = Ps3TicksToMs(node.worstTicks - std::min(node.worstTicks, insideWorst));
   if (self >= s_threshold || selfWorst >= s_threshold * 10.0f)
      Ps3Log("[zone] %7.3f          | %7.3f       | %*s(rest)\n", self, selfWorst, depth * 2 + 2, "");
}

void Print()
{
   if (!s_frames)
      return;
   Ps3Log("[zone] %u frames, longer than 8 ms: %u, 12 ms: %u, 16.7 ms: %u, 33 ms: %u\n", (unsigned)s_frames,
      (unsigned)s_slower[0], (unsigned)s_slower[1], (unsigned)s_slower[2], (unsigned)s_slower[3]);
   char line[200] = "";
   size_t length = 0;
   for (int i = 0; i < kSizeCount; ++i)
      length += snprintf(line + length, sizeof(line) - length, i < kSizeCount - 1 ? " %.0f up to %u," : " %.0f larger",
         (float)s_memory.size[i] / s_frames, (unsigned)kSizes[i]);
   Ps3Log("[zone] memory per frame:%s bytes; %.0f given back; %.2f ms\n", line, (float)s_memory.freed / s_frames,
      Ps3TicksToMs(s_memory.ticks) / s_frames);
   for (const sPs3Counter *counter = s_counters; counter; counter = counter->next)
      if (counter->calls >= s_frames)
         Ps3Log("[zone] %s: %.0f per frame, %.3f ms\n", counter->name, (float)counter->calls / s_frames,
            Ps3TicksToMs(counter->ticks) / s_frames);
   Ps3Log("[zone] mean ms and calls | the longest frame\n");
   for (int i = s_nodes[0].child; i; i = s_nodes[i].next)
      PrintNode(i, 0);
}

// What took longer than usual in a long frame? Parts with the same name are added up.
void Hitches(float ms)
{
   constexpr int kNames = 512, kShown = 14;
   struct sPart
   {
      const char *name;
      float more;
      unsigned calls;
   };
   static sPart part[kNames];
   int parts = 0;
   if (s_hitchWarm > 0)
      --s_hitchWarm;
   const bool print = ms > s_hitch && s_hitchLines > 0 && !s_hitchWarm;
   // Every node comes after its parent.
   memset(s_inside, 0, s_count * sizeof(s_inside[0]));
   for (int i = s_count - 1; i > 0; --i)
   {
      sNode &node = s_nodes[i];
      s_inside[node.parent] += node.frameTicks;
      const float self = Ps3TicksToMs(node.frameTicks - std::min(node.frameTicks, s_inside[i]));
      const float more = self - node.usual;
      if (print && node.frameCalls)
      {
         int at = 0;
         while (at < parts && part[at].name != node.name)
            ++at;
         if (at == parts && parts < kNames)
            part[parts++] = {node.name, 0.0f, 0};
         if (at < parts)
         {
            part[at].more += more;
            part[at].calls += node.frameCalls;
         }
      }
      node.usual += more * (1.0f / 64.0f);
   }
   if (!print)
      return;
   --s_hitchLines;
   std::sort(part, part + parts, [](const sPart &a, const sPart &b) { return a.more > b.more; });
   char line[900] = "";
   size_t length = 0;
   for (int i = 0; i < parts && i < kShown && part[i].more > 0.25f && length < sizeof(line); ++i)
   {
      length += snprintf(line + length, sizeof(line) - length, "%s %.1f %s", i ? "," : "", part[i].more, part[i].name);
      if (part[i].calls > 1 && length < sizeof(line))
         length += snprintf(line + length, sizeof(line) - length, " x%u", part[i].calls);
   }
   Ps3Log("[hitch] %.1f ms:%s\n", ms, line);
}

void EndFrame(uint32_t ticks)
{
   ++s_frames;
   const float ms = Ps3TicksToMs(ticks);
   if (s_hitch > 0.0f)
      Hitches(ms);
   s_slower[0] += ms > 8.0f;
   s_slower[1] += ms > 12.0f;
   s_slower[2] += ms > 16.8f;
   s_slower[3] += ms > 33.5f;
   const bool worst = ticks > s_worst;
   if (worst)
      s_worst = ticks;
   for (int i = 1; i < s_count; ++i)
   {
      sNode &node = s_nodes[i];
      if (worst)
      {
         node.worstTicks = node.frameTicks;
         node.worstCalls = node.frameCalls;
      }
      node.ticks += node.frameTicks;
      node.calls += node.frameCalls;
      node.frameTicks = 0;
      node.frameCalls = 0;
   }
   if (s_printAt && Ps3Ticks() >= s_printAt)
   {
      s_printAt = 0;
      Print();
      Reset();
   }
}

} // namespace

void Ps3CounterAdd(sPs3Counter *counter)
{
   counter->known = true;
   counter->next = s_counters;
   s_counters = counter;
}

void Ps3ZoneBegin(const char *name)
{
   const uintptr_t thread = CurrentThread();
   if (thread != s_thread)
   {
      if (s_thread || strcmp(name, kFrameZone))
         return;
      s_thread = thread;
   }
   if (s_depth >= kDepth)
   {
      ++s_depth;
      return;
   }
   s_stack[s_depth] = FindChild(s_depth ? s_stack[s_depth - 1] : 0, name);
   s_start[s_depth++] = Ps3Ticks();
}

void Ps3ZoneRename(const char *name)
{
   if (CurrentThread() != s_thread || !s_depth || s_depth > kDepth)
      return;
   s_stack[s_depth - 1] = FindChild(s_depth > 1 ? s_stack[s_depth - 2] : 0, name);
}

void Ps3ZoneEnd(void)
{
   if (CurrentThread() != s_thread || !s_depth || --s_depth >= kDepth)
      return;
   const uint32_t ticks = (uint32_t)(Ps3Ticks() - s_start[s_depth]);
   sNode &node = s_nodes[s_stack[s_depth]];
   node.frameTicks += ticks;
   ++node.frameCalls;
   if (!s_depth)
      EndFrame(ticks);
}

void Ps3ZoneEndName(const char *name)
{
   if (CurrentThread() != s_thread || s_depth > kDepth)
      return;
   int depth = s_depth;
   while (depth > 0 && s_nodes[s_stack[depth - 1]].key != name && strcmp(s_nodes[s_stack[depth - 1]].name, name))
      --depth;
   while (depth > 0 && s_depth >= depth)
      Ps3ZoneEnd();
}

void Ps3ZonePrintOpen(void)
{
   char line[400] = "";
   size_t length = 0;
   for (int i = 0; i < s_depth && i < kDepth && length < sizeof(line); ++i)
      length += snprintf(line + length, sizeof(line) - length, " > %s", s_nodes[s_stack[i]].name);
   Ps3Log("[zone] in%s\n", line);
}

void Ps3ZoneHitches(const char *arguments)
{
   if (s_hitch == 0.0f)
      s_hitchWarm = 120;
   s_hitch = 0.0f;
   sscanf(arguments, "%f", &s_hitch);
   s_hitchLines = 200;
}

void Ps3ZoneCommand(const char *arguments)
{
   float seconds = 5.0f;
   s_threshold = 0.03f;
   sscanf(arguments, "%f %f", &seconds, &s_threshold);
   Reset();
   s_printAt = Ps3Ticks() + (uint64_t)(seconds * PS3_TIMEBASE_HZ);
}

// The engine's thread got a block or gave one back (ps3_small.cpp).
void Ps3MemoryGiven(size_t size, uint64_t start)
{
   if (CurrentThread() != s_thread)
      return;
   int i = 0;
   while (size > kSizes[i] && i < kSizeCount - 1)
      ++i;
   ++s_memory.size[i];
   s_memory.ticks += Ps3Ticks() - start;
}

void Ps3MemoryFreed(uint64_t start)
{
   if (CurrentThread() != s_thread)
      return;
   ++s_memory.freed;
   s_memory.ticks += Ps3Ticks() - start;
}
