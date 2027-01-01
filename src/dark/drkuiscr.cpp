/*
@Copyright Looking Glass Studios, Inc.
1996,1997,1998,1999,2000 Unpublished Work.
*/

// $Header: r:/t2repos/thief2/src/dark/drkuiscr.cpp,v 1.5 2000/02/19 13:08:57 toml Exp $
#include <scrptapi.h>
#include <scrptbas.h>
#include <scrptsrv.h>

#include <drkuiscr.h>
#include <appagg.h>
#include <drkmsg.h>
#include <drkbook.h>
#include <drkplinv.h>
#include <str.h>
#include <drkbndui.h>
#include <drkuires.h>
#include <memall.h>
#include <dbmem.h>   // must be last header! 


#ifdef DARK_PLATFORM_PS3
// The hints of the training mission name the keys of a command. Here they name the pad's buttons,
// as they are called on the PS3. Some commands have a counterpart on the pad.
static int GetPadBinds(const char* cmd, cStr* dest, int most)
{
   static const char* const counterparts[][2] =
   {
      {"cycle_item 1", "gamepad_cycle_item 1"},
      {"inv_select sword", "gamepad_cycle_weapon 1"},
      {"inv_select broadhead", "gamepad_cycle_weapon 1"},
      {"clear_weapon", "toggle_weapon"},
   };
   static const char* const buttons[][2] =
   {
      {"pad_a", "Cross"}, {"pad_b", "Circle"}, {"pad_x", "Square"}, {"pad_weapon_toggle", "Triangle"},
      {"pad_lb", "L1"}, {"pad_rb", "R1"}, {"pad_lt", "L2"}, {"pad_rt", "R2"},
      {"pad_leftstick", "L3"}, {"pad_rightstick", "R3"}, {"pad_view", "SELECT"}, {"pad_menu", "START"},
      {"pad_dpad_up", "D-pad up"}, {"pad_dpad_down", "D-pad down"},
      {"pad_dpad_left", "D-pad left"}, {"pad_dpad_right", "D-pad right"},
   };
   for (const auto& counterpart : counterparts)
      if (!strcmp(cmd,counterpart[0]))
      {
         cmd = counterpart[1];
         break;
      }

   cStr controls[16];
   const int n = GetCmdBinds(cmd,controls,16);
   int found = 0;
   for (int i = 0; i < n && found < most; i++)
      for (const auto& button : buttons)
         if (!strcmp(controls[i],button[0]) && found < most)
            dest[found++] = button[1];
   return found;
}
#else
#define GetPadBinds GetCmdBinds
#endif

//
// Dark UI script service
//

DECLARE_SCRIPT_SERVICE_IMPL(cDarkUISrv,DarkUI)
{
   STDMETHOD(TextMessage)(const char* message, int color, int timeout)
   {
      if (timeout == DEFAULT_TIMEOUT)
         timeout = kDefaultMsgTimeout; 
      DarkMessageParams(message,timeout,color); 
      return S_OK; 
   }

   STDMETHOD(ReadBook)(const char* text, const char* art)
      {
         SwitchToDarkBookMode(TRUE,text,art); 
         return S_OK; 
      }

   STDMETHOD_(object,InvItem)()
      {
         AutoAppIPtr(Inventory); 
         return pInventory->Selection(kCurrentItem); 
      }

   STDMETHOD_(object,InvWeapon)()
      {
         AutoAppIPtr(Inventory); 
         return pInventory->Selection(kCurrentWeapon); 
      }

   STDMETHOD(InvSelect)(object obj)
      {
         AutoAppIPtr(Inventory); 
         return pInventory->Select(obj);
      }


   STDMETHOD_(boolean,IsCommandBound)(const string & cmd)
      {
         cStr strings[1]; 
         int n = GetPadBinds(cmd,strings,1); 
         return n > 0;
      }

   STDMETHOD_(string,DescribeKeyBinding)(const string & cmd) 
      {
         cStr strings[16]; 
         int n = GetPadBinds(cmd,strings,16); 

         if (n > 0)
         {
            cStr _or = FetchUIString("misc","between_key_bindings"); 
            cStr result = strings[0]; 

            // concatenate them together 
            for (int i = 1; i < n; i++)
            {
               result += _or;
               result += (const char*)strings[i]; 
            }
            return (const char*)result; 
         }

         return (const char*)FetchUIString("misc","no_key_bindings"); 
      }

   

};

IMPLEMENT_SCRIPT_SERVICE_IMPL(cDarkUISrv,DarkUI);


