// DualShock 3 as a backend of the engine's gamepad layer (gamepad_backend.h).
#include "ps3_gamepad.h"

#include <gamepad.h>
#include <ps3_base.h>

#include <string.h>

#include <io/pad.h>

namespace
{

struct sPort
{
   padData data;
   sGamepadRawState last;
   unsigned packet;
   bool connected;
};

sPort s_ports[GAMEPAD_MAX_CONTROLLERS];
sGamepadRawState s_test;
bool s_ready;

struct sButton
{
   int word; // of padData::button
   unsigned mask;
   eGamepadButton target;
};

const sButton kButtons[] = {
   {2, 0x01, kGamepadButtonView},          // Select
   {2, 0x02, kGamepadButtonLeftStick},     // L3
   {2, 0x04, kGamepadButtonRightStick},    // R3
   {2, 0x08, kGamepadButtonMenu},          // Start
   {2, 0x10, kGamepadButtonDpadUp},
   {2, 0x20, kGamepadButtonDpadRight},
   {2, 0x40, kGamepadButtonDpadDown},
   {2, 0x80, kGamepadButtonDpadLeft},
   {3, 0x04, kGamepadButtonLeftShoulder},  // L1
   {3, 0x08, kGamepadButtonRightShoulder}, // R1
   {3, 0x10, kGamepadButtonY},             // Triangle
   {3, 0x20, kGamepadButtonB},             // Circle
   {3, 0x40, kGamepadButtonA},             // Cross
   {3, 0x80, kGamepadButtonX},             // Square
};

int Axis(unsigned value)
{
   const int axis = ((int)(value & 0xff) - 128) * 258;
   return axis < GAMEPAD_RAW_AXIS_MIN ? GAMEPAD_RAW_AXIS_MIN : axis > GAMEPAD_RAW_AXIS_MAX ? GAMEPAD_RAW_AXIS_MAX : axis;
}

int Init()
{
   if (s_ready)
      return 1;
   if (ioPadInit(7) != 0)
      return 0;
   for (int i = 0; i < GAMEPAD_MAX_CONTROLLERS; ++i)
      ioPadSetPortSetting(i, PAD_SETTINGS_PRESS_ON);
   s_ready = true;
   return 1;
}

void Term()
{
   if (s_ready)
      ioPadEnd();
   s_ready = false;
}

// Reads all ports. The system returns data only if something has changed.
void Read()
{
   padInfo2 info;
   if (ioPadGetInfo2(&info) != 0)
      return;
   for (int i = 0; i < GAMEPAD_MAX_CONTROLLERS; ++i)
   {
      sPort &port = s_ports[i];
      const bool connected = info.port_status[i] != 0;
      if (connected && !port.connected)
      {
         memset(&port.data, 0, sizeof(port.data));
         port.data.button[4] = port.data.button[5] = port.data.button[6] = port.data.button[7] = 128;
         ioPadSetPortSetting(i, PAD_SETTINGS_PRESS_ON);
      }
      port.connected = connected;
      padData fresh;
      if (connected && ioPadGetData(i, &fresh) == 0 && fresh.len > 0)
         port.data = fresh;
   }
}

int Poll(unsigned index, sGamepadRawState *raw)
{
   if (!raw || index >= GAMEPAD_MAX_CONTROLLERS || !s_ready)
      return 0;
   if (index == 0)
      Read();
   memset(raw, 0, sizeof(*raw));
   sPort &port = s_ports[index];
   if (port.connected)
   {
      raw->connected = 1;
      // While the system menu is open the controller belongs to it.
      if (!Ps3SystemMenuOpen())
      {
         const u16 *words = port.data.button;
         for (const sButton &button : kButtons)
            if (words[button.word] & button.mask)
               raw->buttons |= 1u << button.target;
         raw->right_x = Axis(words[4]);
         raw->right_y = -Axis(words[5]);
         raw->left_x = Axis(words[6]);
         raw->left_y = -Axis(words[7]);
         raw->left_trigger = words[18] & 0xff;
         raw->right_trigger = words[19] & 0xff;
         // Without pressure data (some controllers): the digital bits.
         if (!raw->left_trigger && (words[3] & 0x01))
            raw->left_trigger = 255;
         if (!raw->right_trigger && (words[3] & 0x02))
            raw->right_trigger = 255;
      }
   }
   if (index == 0 && s_test.connected)
   {
      raw->connected = 1;
      raw->buttons |= s_test.buttons;
      if (s_test.left_x || s_test.left_y)
      {
         raw->left_x = s_test.left_x;
         raw->left_y = s_test.left_y;
      }
      if (s_test.right_x || s_test.right_y)
      {
         raw->right_x = s_test.right_x;
         raw->right_y = s_test.right_y;
      }
      raw->left_trigger = raw->left_trigger > s_test.left_trigger ? raw->left_trigger : s_test.left_trigger;
      raw->right_trigger = raw->right_trigger > s_test.right_trigger ? raw->right_trigger : s_test.right_trigger;
   }
   sGamepadRawState compare = *raw;
   compare.packet_number = port.last.packet_number;
   if (memcmp(&compare, &port.last, sizeof(compare)) != 0)
      ++port.packet;
   raw->packet_number = port.packet;
   port.last = *raw;
   return 1;
}

void Rumble(unsigned index, float low, float high)
{
   if (index >= GAMEPAD_MAX_CONTROLLERS || !s_ports[index].connected)
      return;
   padActParam motors;
   memset(&motors, 0, sizeof(motors));
   motors.small_motor = high > 0.0f ? 1 : 0;
   motors.large_motor = (u8)(low * 255.0f + 0.5f);
   ioPadSetActDirect(index, &motors);
}

const sGamepadBackendOps s_backend = {"ps3", Init, Term, Poll, Rumble};

} // namespace

extern "C" const sGamepadBackendOps *GamepadSDLBackend(void)
{
   return &s_backend;
}

void Ps3PadSetTestInput(const sGamepadRawState *state)
{
   s_test = *state;
}

int Ps3PadSkipPressed(void)
{
   if (!s_ready)
      Init();
   Read();
   const unsigned mask = (1u << kGamepadButtonA) | (1u << kGamepadButtonB) | (1u << kGamepadButtonMenu);
   if (s_test.connected && (s_test.buttons & mask))
      return 1;
   for (const sPort &port : s_ports)
      if (port.connected && ((port.data.button[2] & 0x08) || (port.data.button[3] & 0x60)))
         return 1;
   return 0;
}
