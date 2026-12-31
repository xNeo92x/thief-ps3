// The controller backend and its test input from the remote console.
#ifndef PS3_GAMEPAD_H
#define PS3_GAMEPAD_H

#include <gamepad_backend.h>

// Input of the remote console, added to the real controller of port 0.
void Ps3PadSetTestInput(const sGamepadRawState *state);
// 1 while Cross, Circle or Start is held on any controller.
int Ps3PadSkipPressed(void);

#endif // PS3_GAMEPAD_H
