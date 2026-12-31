// Sound output of the PS3 (libsrc/sound). TODO: not written yet.
#include <lgsound.h>

BOOL SndCreateOpenALMixer(ISndMixer **mixer, IUnknown *)
{
   *mixer = NULL;
   return FALSE;
}
