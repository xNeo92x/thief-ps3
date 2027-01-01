#include "ps3_profile.h"

#include "ps3_base.h"

#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <vector>

namespace
{

constexpr int kNodes = 2048;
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
      return 0;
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
   Ps3Log("[zone] mean ms and calls | the longest frame\n");
   for (int i = s_nodes[0].child; i; i = s_nodes[i].next)
      PrintNode(i, 0);
}

void EndFrame(uint32_t ticks)
{
   ++s_frames;
   const float ms = Ps3TicksToMs(ticks);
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

void Ps3ZonePrintOpen(void)
{
   char line[400] = "";
   size_t length = 0;
   for (int i = 1; i <= s_depth && i < kDepth && length < sizeof(line); ++i)
      length += snprintf(line + length, sizeof(line) - length, " > %s", s_nodes[s_stack[i]].name);
   Ps3Log("[zone] in%s\n", line);
}

void Ps3ZoneCommand(const char *arguments)
{
   float seconds = 5.0f;
   s_threshold = 0.03f;
   sscanf(arguments, "%f %f", &seconds, &s_threshold);
   Reset();
   s_printAt = Ps3Ticks() + (uint64_t)(seconds * PS3_TIMEBASE_HZ);
}
