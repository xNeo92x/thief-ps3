// Searching and moving lists of 16-bit numbers, eight at once.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// The lists start at multiples of 16 bytes. There are 8 numbers in front of them and 40 behind
// them that belong to nobody else.

// Where the first of the smallest numbers is. The 32 numbers behind the list have to be 0xffff.
int Ps3FirstSmallest(const unsigned short *numbers, int count);
// Where a number is, or count.
int Ps3FindNumber(const unsigned short *numbers, int count, unsigned short number);
// Moves the numbers from a place to the end of the list up or down by so many places. What
// stands behind the list moves with them.
void Ps3MoveNumbers(unsigned short *numbers, int from, int count, int by);

#ifdef __cplusplus
}
#endif
