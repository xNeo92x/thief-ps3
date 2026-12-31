// The movies (AVI files with Indeo video) are not played yet: opening one
// fails, and the engine goes on without it.
#include <aggmemb.h>
#include <movieapi.h>

class cPs3MoviePlayer final : public IMoviePlayer1
{
   DECLARE_SIMPLE_AGGREGATION(cPs3MoviePlayer);

public:
   explicit cPs3MoviePlayer(IUnknown *outer)
   {
      INIT_AGGREGATION_1(outer, IID_IMoviePlayer1, this, kPriorityLibrary, nullptr);
   }
   ~cPs3MoviePlayer() {}
   STDMETHOD_(BOOL, Open)(const char *, int, int, int, int) override { return FALSE; }
   STDMETHOD_(void, Close)() override {}
   STDMETHOD_(BOOL, CanPlay)() override { return FALSE; }
   STDMETHOD_(BOOL, Play)(int) override { return FALSE; }
   STDMETHOD_(BOOL, Pause)() override { return FALSE; }
   STDMETHOD_(BOOL, Stop)() override { return TRUE; }
   STDMETHOD_(BOOL, GetVolume)(long *volume) override
   {
      *volume = m_volume;
      return TRUE;
   }
   STDMETHOD_(BOOL, SetVolume)(long volume) override
   {
      m_volume = volume;
      return TRUE;
   }
   STDMETHOD_(eMP1State, GetState)() override { return kMP1NothingOpen; }
   STDMETHOD_(void, SetTermKeys)(char *) override {}

private:
   long m_volume{};
};

IMPLEMENT_SIMPLE_AGGREGATION_SELF_DELETE(cPs3MoviePlayer);

extern "C" bool DarkMoviePlaybackActive(void)
{
   return false;
}

extern "C" tResult LGAPI _MoviePlayerCreate(REFIID, void **player, IUnknown *outer, REFCLSID, unsigned)
{
   if (!outer)
      return E_INVALIDARG;
   auto *created = new cPs3MoviePlayer(outer);
   if (player)
      *player = created;
   return S_OK;
}
