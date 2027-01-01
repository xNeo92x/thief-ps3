// The engine's mixer and samples (libsrc/sound) on top of the PS3's sound output
// (ps3/sound): the base classes do lists, groups, fades and callbacks, this file
// the parts that differ between systems.
#include <lgsndi.h>
#include <comtools.h>
#include <lg.h>
#include <mixerlck.h>

#include <sndplatform.h>
#include "ps3_sound.h"

#include <platform_services.h>
#include <tracy/Tracy.hpp>
#include <ps3_base.h>
#include <sound_out.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IS_STREAM  (mStateFlags & kSndFlagStream)
#define IS_LOOP    (mStateFlags & kSndFlagLooped)
#define IS_AUDIBLE (mStateFlags & kSndFlagAudible)
#define MIXER_MUTEX cMixerAutoLock mixerLock(mpMixer->MutexRef())

namespace
{

// Streams get a ring of 0.5 to 1 second, whatever size the game asks for: a
// looped sound asks for its whole length.
constexpr uint32 kRingShortest = 500; // ms
constexpr uint32 kRingLongest = 1000;

template <class T> T Clamp(T value, T low, T high)
{
   return value < low ? low : value > high ? high : value;
}

bool s_trace;

// A recording for tests, see ps3_sound.h.
float *s_record;
uint32_t s_recordFrames;
char s_recordName[64];

void SaveRecording()
{
   if (!s_record || sound::RecordedFrames() < s_recordFrames)
      return;
   sound::Record(NULL, 0);
   char path[128];
   snprintf(path, sizeof(path), PS3_USR_DIR "/%s.raw", s_recordName);
   FILE *file = fopen(path, "wb");
   if (file)
   {
      fwrite(s_record, 8, s_recordFrames, file);
      fclose(file);
   }
   Ps3Log("[sound] recording %s\n", file ? path : "failed");
   free(s_record);
   s_record = NULL;
}

float MillibelsToGain(int32 millibels)
{
   return millibels <= kSndMinVolume ? 0.0f : powf(10.0f, (float)millibels * (1.0f / 2000.0f));
}

// Coefficient of a one-pole filter that lets this share through at 5 kHz.
float LowpassFor(float gainAt5kHz)
{
   if (gainAt5kHz >= 0.999f)
      return 1.0f;
   const float g = gainAt5kHz < 0.001f ? 0.001f : gainAt5kHz;
   const float k = (1.0f - g * g) / (2.0f * g * g * (1.0f - 0.7933533f)); // cos(2 pi 5000 / 48000)
   return (sqrtf(1.0f + 4.0f * k) - 1.0f) / (2.0f * k);
}

float Dot(const sSndVector &a, const sSndVector &b)
{
   return a.x * b.x + a.y * b.y + a.z * b.z;
}

// ---- Mixer ---------------------------------------------------------------------------

class cPs3SndSample;

class cPs3SndMixer : public cSndMixer
{
   DECLARE_UNAGGREGATABLE();

public:
   cPs3SndMixer();
   virtual ~cPs3SndMixer();

   STDMETHOD_(eSndError, Init)(sSndSetup *setup, uint32 channels, sSndAttribs *attribs);
   STDMETHOD_(ISndSample *, CreateRawSample)(eSndSampleCreateFlagSet flags, void *data, uint32 len,
      uint32 samples, sSndAttribs *attribs);
   STDMETHOD_(void, Update)(void);
   STDMETHOD_(void, Pause)(void);
   STDMETHOD_(void, Resume)(void);
   STDMETHOD_(void, Set3DPosition)(sSndVector *position);
   STDMETHOD_(void, Set3DOrientation)(sSndVector *front, sSndVector *top);
   STDMETHOD_(void, Set3DVelocity)(sSndVector *velocity);
   STDMETHOD_(void, Set3DEnvironment)(sSndEnvironment *environment);
   STDMETHOD_(void, Set3DMethod)(eSnd3DMethod method);
   STDMETHOD_(void, Get3DMethodCapabilities)(uint32 *methods);
   STDMETHOD_(void, Set3DDeferMode)(BOOL defer);
   STDMETHOD_(void, FreeHWChannelCount)(int32 *channels, int32 *channels3D);
   STDMETHOD_(int32, Init3DReverb)(void);
   STDMETHOD_(void, Shutdown3DReverb)(void);
   STDMETHOD_(BOOL, Have3DReverb)(void);
   STDMETHOD_(BOOL, CanDo3DReverb)(void);
   STDMETHOD_(BOOL, Set3DReverbSettings)(ReverbSettings *settings);
   STDMETHOD_(BOOL, Get3DReverbSettings)(ReverbSettings *settings);
   STDMETHOD_(BOOL, Have3DOcclusion)(void);
   STDMETHOD_(const char *, GetBackendName)(void);
   STDMETHOD_(uint32, GetCapabilities)(void);
   STDMETHOD_(int32, Kludge)(int selector, void *data, int32 size);

   // Gains of the left and right channel for a sound at this place.
   void Pan3D(const sSndVector &position, bool headRelative, float minimum, float maximum, float *left,
      float *right) const;

private:
   void UpdateReverb(void);
   void RefreshSamples(void);

   bool mStarted;
   bool mReverb;
   ReverbSettings mReverbSettings;
   uint64_t mReportTime;
};

class cPs3SndSample : public cSndSample
{
   DECLARE_UNAGGREGATABLE();

public:
   cPs3SndSample(cPs3SndMixer *mixer, eSndSampleCreateFlagSet flags);
   virtual ~cPs3SndSample();

   STDMETHOD_(void, SetPan)(int32 pan);
   STDMETHOD_(void, SetFrequency)(uint32 frequency);
   STDMETHOD_(uint32, AvailToWrite)(void);
   STDMETHOD_(void, CheckStream)(void);
   STDMETHOD_(BOOL, BufferReady)(uint32 len);
   STDMETHOD_(eSndError, LoadBufferIndirect)(SndLoadFunction loader, void *data, uint32 len);
   STDMETHOD_(void, SilenceFill)(uint32 bytes);
   STDMETHOD_(void, Set3DPosition)(sSndVector *position);
   STDMETHOD_(void, Set3DVelocity)(sSndVector *velocity);
   STDMETHOD_(void, Set3DConeAngles)(uint32 inside, uint32 outside);
   STDMETHOD_(void, Set3DConeOrientation)(sSndVector *orientation);
   STDMETHOD_(void, Set3DDistanceRange)(float minimum, float maximum);
   STDMETHOD_(void, Set3DMode)(eSnd3DMode mode);
   STDMETHOD_(void, SetAmbientVolume)(int32 volume);
   STDMETHOD_(void, Set3DMethod)(eSnd3DMethod method);
   STDMETHOD_(eSnd3DMethod, Get3DMethod)(void);
   STDMETHOD_(void, Set3DReverbMix)(float mix);
   STDMETHOD_(void, Set3DOcclusion)(int32 millibels);
   STDMETHOD_(int32, Kludge)(int selector, void *data, int32 size);

   virtual BOOL IsPlaying(void);
   virtual BOOL MakeAudible(void);
   // Passes volume, pan, place, occlusion and reverb on.
   void UpdateMix(void);
   bool Positional(void) const { return m3DMethod != kSnd3DMethodNone; }

protected:
   virtual void LLStop(void);
   virtual void LLRelease(void);
   virtual void LLInit(void);
   virtual eSndError LLStart(void);
   virtual void LLPause(void);
   virtual void LLResume(void);
   virtual void LLUnMute(void);
   virtual void LLSetPosition(uint32 position);
   virtual uint32 LLGetPosition(void);
   virtual void LLSetVolume(int32 volume);

private:
   void Fill(void);

   cPs3SndMixer *mpPs3Mixer;
   sound::sVoice *mpVoice; // while the sample is audible
   float mGain;
   float mReverbMix;
   int32 mOcclusion;
};

} // namespace

bool Ps3SoundCommand(const char *command, const char *arguments)
{
   if (!strcmp(command, "sounds"))
      s_trace = atoi(arguments) != 0;
   else if (!strcmp(command, "mute"))
      sound::SetLevel(atoi(arguments) ? 0.0f : 1.0f);
   else if (!strcmp(command, "level")) // 0.001: a recording that nobody hears
      sound::SetLevel((float)atof(arguments));
   else if (!strcmp(command, "record"))
   {
      float seconds = 10.0f;
      if (s_record || sscanf(arguments, "%63s %f", s_recordName, &seconds) < 1)
         return true;
      s_recordFrames = (uint32_t)(seconds * 48000.0f);
      s_record = (float *)malloc(s_recordFrames * 8);
      if (s_record)
         sound::Record(s_record, s_recordFrames);
   }
   else
      return false;
   return true;
}

BOOL SndCreateOpenALMixer(ISndMixer **mixer, IUnknown *outer)
{
   if (!mixer || outer)
      return FALSE;
   *mixer = new cPs3SndMixer;
   return TRUE;
}

IMPLEMENT_UNAGGREGATABLE_SELF_DELETE(cPs3SndMixer, ISndMixer);
IMPLEMENT_UNAGGREGATABLE_SELF_DELETE(cPs3SndSample, ISndSample);

cPs3SndMixer::cPs3SndMixer() : mStarted(false), mReverb(false), mReportTime(0)
{
   memset(&mReverbSettings, 0, sizeof(mReverbSettings));
   mReverbSettings.flags = kREVERB_FlagType;
   mReverbSettings.type = kREVERB_Generic;
   mReverbSettings.level = 1.0f;
}

cPs3SndMixer::~cPs3SndMixer()
{
   Destroy();
   if (mStarted)
      sound::Shutdown();
}

STDMETHODIMP_(eSndError) cPs3SndMixer::Init(sSndSetup *, uint32 channels, sSndAttribs *attribs)
{
   if (mStarted)
      return kSndDeviceAlready;
   mStarted = sound::Start();
   if (!mStarted)
      return kSndCantCreateDevice;

   mNumMixerChans = mNumFreeMixerChans = (int32)channels;
   if (attribs)
      mPrimaryAttribs = *attribs;
   else
      memset(&mPrimaryAttribs, 0, sizeof(mPrimaryAttribs));
   mPrimaryAttribs.dataType = kSndDataPCM;
   mPrimaryAttribs.sampleRate = 48000;
   mPrimaryAttribs.bitsPerSample = 16;
   mPrimaryAttribs.nChannels = 2;
   mPrimaryAttribs.bytesPerBlock = 4;
   mPrimaryAttribs.samplesPerBlock = 1;
   mPrimaryAttribs.numSamples = ~0u;
   for (int32 &volume : mGroupVolumes)
      volume = 0;
   mGroupFadesActive = FALSE;
   mMasterVolume = 0;
   mTimerState = eSndTimerUnknown;
   return kSndOk;
}

STDMETHODIMP_(ISndSample *) cPs3SndMixer::CreateRawSample(eSndSampleCreateFlagSet flags, void *data,
   uint32 len, uint32 samples, sSndAttribs *attribs)
{
   cPs3SndSample *sample = new cPs3SndSample(this, flags);
   if (!sample->Init(attribs, data, len, samples))
   {
      SafeRelease(sample);
      return NULL;
   }
   if (flags != kSndSampleStream && flags != kSndSampleInternal && data)
   {
      if (sample->MakeAudible())
         sample->LoadBuffer((uint8 *)data, len);
      else
         SafeRelease(sample);
   }
   if (sample)
      sample->SetGroupVolume(mMasterVolume + mGroupVolumes[0]);
   return sample;
}

STDMETHODIMP_(void) cPs3SndMixer::Update(void)
{
   {
      ZoneScopedN("Sound: listener");
      RefreshSamples(); // the listener has moved
   }
   {
      ZoneScopedN("Sound: samples");
      SndRunTimers(); // the faders
      cSndMixer::Update();
   }
   {
      ZoneScopedN("Sound: collect");
      sound::Collect();
   }
   SaveRecording();
#ifdef WARN_ON
   const uint64_t now = Ps3Ticks();
   if (now - mReportTime > 5ull * PS3_TIMEBASE_HZ)
   {
      const bool first = !mReportTime;
      mReportTime = now;
      const sound::sStats stats = sound::TakeStats();
      if (!first && (stats.voicesMax || stats.late))
         Ps3Log("[sound] voices %.1f (most %u), SPU %.0f us per block (most %.0f), PPU %.1f us, "
                "late %u, skipped %u, empty %u, peak %.2f\n",
            stats.voices, stats.voicesMax, stats.spuUs, stats.spuMaxUs, stats.ppuUs, stats.late,
            stats.skipped, stats.empty, stats.peak);
   }
#endif
}

STDMETHODIMP_(void) cPs3SndMixer::Pause(void) { sound::SetPaused(true); }
STDMETHODIMP_(void) cPs3SndMixer::Resume(void) { sound::SetPaused(false); }

// ---- 3D: only used if the player picks the 3D device in the options --------------------

STDMETHODIMP_(void) cPs3SndMixer::Set3DPosition(sSndVector *position) { m3DPosition = *position; }

STDMETHODIMP_(void) cPs3SndMixer::Set3DOrientation(sSndVector *front, sSndVector *top)
{
   m3DFrontVector = *front;
   m3DTopVector = *top;
}

STDMETHODIMP_(void) cPs3SndMixer::Set3DVelocity(sSndVector *velocity) { m3DVelocity = *velocity; }

STDMETHODIMP_(void) cPs3SndMixer::Set3DEnvironment(sSndEnvironment *environment)
{
   m3DEnvironment = *environment;
}

STDMETHODIMP_(void) cPs3SndMixer::Set3DMethod(eSnd3DMethod method) { m3DMixMethod = method; }

STDMETHODIMP_(void) cPs3SndMixer::Get3DMethodCapabilities(uint32 *methods)
{
   if (methods)
      *methods = kSnd3DMethodNone | kSnd3DMethodPanVol | kSnd3DMethodSoftware;
}

STDMETHODIMP_(void) cPs3SndMixer::Set3DDeferMode(BOOL defer) { m3DDeferFlag = defer != FALSE; }

STDMETHODIMP_(void) cPs3SndMixer::FreeHWChannelCount(int32 *channels, int32 *channels3D)
{
   if (channels)
      *channels = 0;
   if (channels3D)
      *channels3D = 0;
}

void cPs3SndMixer::Pan3D(const sSndVector &position, bool headRelative, float minimum, float maximum,
   float *left, float *right) const
{
   sSndVector to = position;
   if (!headRelative)
   {
      to.x -= m3DPosition.x;
      to.y -= m3DPosition.y;
      to.z -= m3DPosition.z;
   }
   const float distance = sqrtf(Dot(to, to));
   float gain = 1.0f;
   if (m3DEnvironment.rolloffFactor > 0.0f && distance > minimum && minimum > 0.0f)
   {
      const float far = distance > maximum ? maximum : distance;
      gain = minimum / (minimum + m3DEnvironment.rolloffFactor * (far - minimum));
   }
   // 1 = to the left of the head. The left vector is top x front.
   const sSndVector &f = m3DFrontVector, &t = m3DTopVector;
   const sSndVector side = {t.y * f.z - t.z * f.y, t.z * f.x - t.x * f.z, t.x * f.y - t.y * f.x};
   const float where = distance > 0.01f ? Dot(to, side) / distance : 0.0f;
   // Equal power, and the far ear still hears something.
   const float angle = (1.0f - Clamp(where, -1.0f, 1.0f) * 0.85f) * (3.14159265f / 4.0f);
   *left = gain * 1.41421356f * cosf(angle);
   *right = gain * 1.41421356f * sinf(angle);
}

void cPs3SndMixer::RefreshSamples(void)
{
   if (m3DMixMethod == kSnd3DMethodNone)
      return;
   cMixerAutoLock lock(mMutex);
   for (cSndSample *sample = mpAudibleListHead; sample; sample = sample->Next())
      if (((cPs3SndSample *)sample)->Positional())
         ((cPs3SndSample *)sample)->UpdateMix();
}

// ---- Reverb -----------------------------------------------------------------------------

STDMETHODIMP_(int32) cPs3SndMixer::Init3DReverb(void)
{
   mReverb = true;
   UpdateReverb();
   return kREVERB_InitOK_SW;
}

STDMETHODIMP_(void) cPs3SndMixer::Shutdown3DReverb(void)
{
   mReverb = false;
   UpdateReverb();
}

STDMETHODIMP_(BOOL) cPs3SndMixer::Have3DReverb(void) { return mReverb; }
STDMETHODIMP_(BOOL) cPs3SndMixer::CanDo3DReverb(void) { return TRUE; }

STDMETHODIMP_(BOOL) cPs3SndMixer::Set3DReverbSettings(ReverbSettings *settings)
{
   if (!settings)
      return FALSE;
   if (settings->flags & kREVERB_FlagType)
      mReverbSettings.type = settings->type;
   if (settings->flags & kREVERB_FlagLevel)
      mReverbSettings.level = settings->level;
   if (settings->flags & kREVERB_FlagDecay)
      mReverbSettings.decay = settings->decay;
   if (settings->flags & kREVERB_FlagDamping)
      mReverbSettings.damping = settings->damping;
   mReverbSettings.flags |= settings->flags;
   UpdateReverb();
   return TRUE;
}

STDMETHODIMP_(BOOL) cPs3SndMixer::Get3DReverbSettings(ReverbSettings *settings)
{
   if (!settings)
      return FALSE;
   *settings = mReverbSettings;
   return TRUE;
}

void cPs3SndMixer::UpdateReverb(void)
{
   // The rooms of EAX 1, in the order of its presets.
   struct sPreset { float diffusion, gain, gainHigh, decay, decayHigh; };
   static const sPreset presets[] = {
      {1.00f, 0.32f, 0.89f,  1.49f, 0.83f}, // generic
      {1.00f, 0.25f, 0.10f,  0.17f, 0.10f}, // padded cell
      {1.00f, 0.42f, 0.59f,  0.40f, 0.83f}, // room
      {1.00f, 0.32f, 0.25f,  1.49f, 0.54f}, // bathroom
      {1.00f, 0.32f, 0.00f,  0.50f, 0.10f}, // living room
      {1.00f, 0.50f, 0.71f,  2.31f, 0.64f}, // stone room
      {1.00f, 0.40f, 0.58f,  4.32f, 0.59f}, // auditorium
      {1.00f, 0.50f, 0.56f,  3.92f, 0.70f}, // concert hall
      {1.00f, 0.50f, 1.00f,  2.91f, 1.30f}, // cave
      {1.00f, 0.36f, 0.45f,  7.24f, 0.33f}, // arena
      {1.00f, 0.50f, 0.32f, 10.05f, 0.23f}, // hangar
      {1.00f, 0.25f, 0.01f,  0.30f, 0.10f}, // carpeted hallway
      {1.00f, 0.36f, 0.71f,  1.49f, 0.59f}, // hallway
      {1.00f, 0.44f, 0.64f,  2.70f, 0.79f}, // stone corridor
      {0.30f, 0.32f, 0.73f,  1.49f, 0.86f}, // alley
      {0.30f, 0.15f, 0.54f,  1.49f, 0.54f}, // forest
      {0.50f, 0.32f, 0.67f,  1.49f, 0.67f}, // city
      {0.27f, 0.27f, 0.21f,  1.49f, 0.21f}, // mountains
      {1.00f, 1.00f, 0.32f,  1.49f, 0.83f}, // quarry
      {0.21f, 0.21f, 0.50f,  1.49f, 0.50f}, // plain
      {1.00f, 1.00f, 1.00f,  1.65f, 1.50f}, // parking lot
      {0.80f, 0.32f, 0.32f,  2.81f, 0.14f}, // sewer pipe
      {1.00f, 0.36f, 0.01f,  1.49f, 0.10f}, // under water
      {0.50f, 0.43f, 1.00f,  8.39f, 1.39f}, // drugged
      {0.60f, 0.36f, 0.63f, 17.23f, 0.56f}, // dizzy
      {0.50f, 0.49f, 0.84f,  7.56f, 0.91f}, // psychotic
   };
   static_assert(sizeof(presets) / sizeof(presets[0]) == kREVERB_COUNT, "one preset per room type");
   const sPreset &preset = presets[Clamp((int)mReverbSettings.type, 0, (int)kREVERB_COUNT - 1)];
   sound::sReverb reverb;
   reverb.gain = mReverb ? preset.gain * 1.26f : 0.0f;
   if (mReverbSettings.flags & kREVERB_FlagLevel)
      reverb.gain *= Clamp(mReverbSettings.level, 0.0f, 1.0f);
   reverb.gainHigh = preset.gainHigh;
   reverb.decay = (mReverbSettings.flags & kREVERB_FlagDecay) ?
      Clamp(mReverbSettings.decay, 0.1f, 20.0f) : preset.decay;
   reverb.decayHigh = (mReverbSettings.flags & kREVERB_FlagDamping) ?
      Clamp(mReverbSettings.damping, 0.1f, 2.0f) : preset.decayHigh;
   reverb.diffusion = preset.diffusion;
   sound::SetReverb(reverb);
}

STDMETHODIMP_(BOOL) cPs3SndMixer::Have3DOcclusion(void)
{
   return mReverb && m3DMixMethod != kSnd3DMethodNone;
}

STDMETHODIMP_(const char *) cPs3SndMixer::GetBackendName(void) { return "ps3"; }

STDMETHODIMP_(uint32) cPs3SndMixer::GetCapabilities(void)
{
   return kSndCapPositional | kSndCapReverb | kSndCapOcclusion;
}

STDMETHODIMP_(int32) cPs3SndMixer::Kludge(int, void *, int32) { return 0; }

// ---- Sample --------------------------------------------------------------------------------

cPs3SndSample::cPs3SndSample(cPs3SndMixer *mixer, eSndSampleCreateFlagSet flags)
   : cSndSample(mixer, flags), mpPs3Mixer(mixer), mpVoice(NULL), mGain(1.0f), mReverbMix(0.0f),
     mOcclusion(0)
{
}

cPs3SndSample::~cPs3SndSample()
{
   MIXER_MUTEX;
   if (mpVoice)
   {
      mpMixer->DoTrace((void *)(uintptr_t)mBufferLen, kSndBufferFree);
      LLRelease();
      mpMixer->FreeChannel();
   }
}

BOOL cPs3SndSample::MakeAudible(void)
{
   MIXER_MUTEX;
   if (IS_AUDIBLE)
      return TRUE;
   if (mAttribs.dataType != kSndDataPCM || !mBytesPerSample || mAttribs.nChannels > 2 ||
       !mpMixer->AllocChannel(this))
      return FALSE;

   sound::sFormat format;
   format.rate = mAttribs.sampleRate;
   format.stereo = mAttribs.nChannels == 2;
   format.bits8 = mAttribs.bitsPerSample == 8;
   uint32 frames = mBufferLen / mBytesPerSample;
   if (IS_STREAM)
      frames = Clamp(frames, format.rate * kRingShortest / 1000, format.rate * kRingLongest / 1000);
   mpVoice = sound::Create(format, frames, IS_STREAM != 0);
   if (!mpVoice)
   {
      mpMixer->FreeChannel();
      return FALSE;
   }
   mLastWrite = 0;

   MoveToList(mpMixer->AudibleHead());
   SetFlags(kSndFlagAudible);
   mpMixer->DoTrace((void *)(uintptr_t)mBufferLen, kSndBufferAllocate);
   mGroupVolume = mpMixer->GetGroupVolume(mGroup) + mpMixer->GetMasterVolume();
   SetVolume(mVolume);
   SetFrequency((uint32)mFrequency);
   return TRUE;
}

void cPs3SndSample::LLInit(void) {}

void cPs3SndSample::LLRelease(void)
{
   sound::Destroy(mpVoice);
   mpVoice = NULL;
}

eSndError cPs3SndSample::LLStart(void)
{
   if (!mpVoice)
      return kSndUnknownError;
   Fill();
   if (mInitBuffPos != -1)
   {
      SetPosition((uint32)mInitBuffPos);
      mInitBuffPos = -1;
   }
   sound::Play(mpVoice, IS_LOOP != 0);
   if (s_trace)
      Ps3Log("[sound] at %u: %s, %u Hz, %u bit, %u frames%s%s, volume %d, pan %d\n",
         (unsigned)PlatformMilliseconds(), mpName, (unsigned)mFrequency, (unsigned)mAttribs.bitsPerSample,
         (unsigned)mNumSamples, IS_STREAM ? ", stream" : "", IS_LOOP ? ", loop" : "",
         (int)(mVolume + mGroupVolume), (int)mPan);
   return kSndOk;
}

void cPs3SndSample::LLStop(void)
{
   if (mpVoice)
      sound::Pause(mpVoice);
}

void cPs3SndSample::LLPause(void)
{
   if (mpVoice)
      sound::Pause(mpVoice);
}

void cPs3SndSample::LLResume(void)
{
   if (mpVoice)
      sound::Play(mpVoice, IS_LOOP != 0);
}

void cPs3SndSample::LLUnMute(void)
{
   if (!MakeAudible() || !fnFillCB)
      return;
   // A sound that is not a stream is loaded completely, whatever its position.
   const uint32 position = mBasePos;
   if (!IS_STREAM)
      mBasePos = 0;
   Fill();
   if (!IS_STREAM)
      SetPosition(position);
}

BOOL cPs3SndSample::IsPlaying(void)
{
   if (!mpVoice || mState != kSndStatePlaying)
      return FALSE;
   return (mStateFlags & kSndFlagPaused) || sound::Playing(mpVoice);
}

// For streams, SetPosition() has set mBasePos to the new position.
void cPs3SndSample::LLSetPosition(uint32 position)
{
   if (mpVoice)
      sound::SetPosition(mpVoice, position / mBytesPerSample);
}

uint32 cPs3SndSample::LLGetPosition(void)
{
   if (!mpVoice)
      return mBasePos;
   const uint32 position = sound::Position(mpVoice);
   if (!IS_STREAM)
      return position;
   return mNumSamples ? (mBasePos + position) % mNumSamples : mBasePos + position;
}

// ---- Data --------------------------------------------------------------------------------------

STDMETHODIMP_(uint32) cPs3SndSample::AvailToWrite(void)
{
   if (!mpVoice)
      return 0;
   if (IS_STREAM)
      return sound::RingRoom(mpVoice) * mBytesPerSample;
   return mLastWrite == 0 ? mBufferLen : 0;
}

STDMETHODIMP_(BOOL) cPs3SndSample::BufferReady(uint32 len)
{
   return len == 0 || (mpVoice && len <= AvailToWrite());
}

// Has the source write as much as there is room for.
void cPs3SndSample::Fill(void)
{
   const uint32 available = AvailToWrite();
   if (!fnFillCB || !available)
      return;
   ZoneScopedN("Sound: fill");
   fnFillCB(this, mpFillCBData, available);
   ClearFlags(kSndFlagResyncNeeded); // the source knows the position now
}

STDMETHODIMP_(eSndError) cPs3SndSample::LoadBufferIndirect(SndLoadFunction loader, void *loaderData,
   uint32 len)
{
   if (IS_STREAM && len == 0)
   {
      SetFlags(kSndFlagEndOfData);
      return kSndOk;
   }
   if (!loader || len > AvailToWrite())
      return kSndUnknownError;
   uint32 left = len;
   if (!IS_STREAM)
      left -= len % mBytesPerSample; // the buffer holds whole frames
   while (left)
   {
      uint32 bytes = left;
      void *to = sound::Samples(mpVoice);
      if (IS_STREAM)
      {
         uint32 frames;
         to = sound::RingWrite(mpVoice, &frames);
         if (frames < bytes / mBytesPerSample)
            bytes = frames * mBytesPerSample;
         if (!frames)
            break;
      }
      // The loader may have the data somewhere else already.
      const void *from = loader(loaderData, to, bytes);
      if (from != to)
         memcpy(to, from, bytes);
      if (IS_STREAM)
         sound::RingWritten(mpVoice, bytes / mBytesPerSample);
      left -= bytes;
   }
   mLastWrite += len;
   return kSndOk;
}

STDMETHODIMP_(void) cPs3SndSample::SilenceFill(uint32 bytes)
{
   struct sSilence
   {
      static void *Load(void *value, void *to, uint32 bytes)
      {
         return memset(to, *(const int *)value, bytes);
      }
   };
   int value = mAttribs.bitsPerSample == 8 ? 0x80 : 0;
   if (bytes)
      LoadBufferIndirect(sSilence::Load, &value, bytes);
}

STDMETHODIMP_(void) cPs3SndSample::CheckStream(void)
{
   if (!IS_STREAM || !mpVoice || mState != kSndStatePlaying || (mStateFlags & kSndFlagPaused))
      return;
   if (mStateFlags & kSndFlagEndOfData)
   {
      if (!sound::RingQueued(mpVoice))
         DeferredStop();
      return;
   }
   // Not in tiny pieces with every frame.
   if (sound::RingRoom(mpVoice) >= sound::RingSize(mpVoice) / 4)
      Fill();
}

// ---- Volume, pitch and place ---------------------------------------------------------------------

void cPs3SndSample::UpdateMix(void)
{
   if (!mpVoice)
      return;
   sound::sMix mix;
   if (Positional())
      mpPs3Mixer->Pan3D(m3DPosition, m3DMode == kSnd3DModeHeadRelative, m3DMinDistance, m3DMaxDistance,
         &mix.left, &mix.right);
   else
   {
      // As with DirectSound: the pan is how much weaker the far side is, in millibels.
      mix.left = mPan > 0 ? MillibelsToGain(-mPan) : 1.0f;
      mix.right = mPan < 0 ? MillibelsToGain(mPan) : 1.0f;
   }
   mix.left *= mGain;
   mix.right *= mGain;
   mix.wet = mpPs3Mixer->Have3DReverb() ? mGain * mReverbMix : 0.0f;
   mix.lowpass = mpPs3Mixer->Have3DOcclusion() ? LowpassFor(MillibelsToGain(mOcclusion)) : 1.0f;
   sound::SetMix(mpVoice, mix);
}

void cPs3SndSample::LLSetVolume(int32 volume)
{
   mGain = MillibelsToGain(volume);
   UpdateMix();
}

STDMETHODIMP_(void) cPs3SndSample::SetPan(int32 pan)
{
   mPan = Clamp(pan, (int32)kSndPanLeft, (int32)kSndPanRight);
   UpdateMix();
}

STDMETHODIMP_(void) cPs3SndSample::SetFrequency(uint32 frequency)
{
   mFrequency = (int32)Clamp(frequency, (uint32)kSndMinFrequency, (uint32)kSndMaxFrequency);
   if (mpVoice)
      sound::SetRate(mpVoice, (uint32)mFrequency);
}

STDMETHODIMP_(void) cPs3SndSample::Set3DPosition(sSndVector *position)
{
   m3DPosition = *position; // the mixer's Update() passes it on
}

STDMETHODIMP_(void) cPs3SndSample::Set3DVelocity(sSndVector *velocity) { m3DVelocity = *velocity; }

STDMETHODIMP_(void) cPs3SndSample::Set3DConeAngles(uint32 inside, uint32 outside)
{
   m3DConeInnerAngle = inside;
   m3DConeOuterAngle = outside;
}

STDMETHODIMP_(void) cPs3SndSample::Set3DConeOrientation(sSndVector *orientation)
{
   m3DConeOrientation = *orientation;
}

STDMETHODIMP_(void) cPs3SndSample::Set3DDistanceRange(float minimum, float maximum)
{
   m3DMinDistance = minimum;
   m3DMaxDistance = maximum;
}

STDMETHODIMP_(void) cPs3SndSample::Set3DMode(eSnd3DMode mode) { m3DMode = mode; }
STDMETHODIMP_(void) cPs3SndSample::SetAmbientVolume(int32 volume) { mAmbientVolume = volume; }

STDMETHODIMP_(void) cPs3SndSample::Set3DMethod(eSnd3DMethod method)
{
   m3DMethod = method;
   UpdateMix();
}

STDMETHODIMP_(eSnd3DMethod) cPs3SndSample::Get3DMethod(void) { return m3DMethod; }

STDMETHODIMP_(void) cPs3SndSample::Set3DReverbMix(float mix)
{
   mReverbMix = Clamp(mix, 0.0f, 1.0f);
   UpdateMix();
}

STDMETHODIMP_(void) cPs3SndSample::Set3DOcclusion(int32 millibels)
{
   mOcclusion = Clamp(millibels, (int32)kSndMinVolume, (int32)0);
   UpdateMix();
}

STDMETHODIMP_(int32) cPs3SndSample::Kludge(int, void *, int32) { return 0; }
