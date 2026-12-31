#pragma once

// Console commands (see ps3_events.cpp) separated by ";", done from the first
// frame on, before those that arrive over the network.
void Ps3ConsoleQueue(const char *commands);
