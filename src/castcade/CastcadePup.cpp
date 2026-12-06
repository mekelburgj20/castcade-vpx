// license:GPLv3+

#include "stdafx.h"
#include "CastcadePup.h"
#include "CastcadeFrameRing.h"

#include <cstdarg>
#include <cstdio>

// See CastcadePup.h.

namespace castcade
{

namespace
{

constexpr int64_t kOpenRetryUs = 1000000;   // a missing ring is looked for again once a second
constexpr int64_t kOpenLogUs = 30000000;    // and said so once in 30 s
constexpr int64_t kStalledUs = 3000000;     // a watch whose pictures stop this long shows the own backglass again

std::string PupFmt(const char* const fmt, ...)
{
   char buf[512];
   va_list ap;
   va_start(ap, fmt);
   const int n = vsnprintf(buf, sizeof(buf), fmt, ap);
   va_end(ap);
   return n < 0 ? std::string() : std::string(buf, (size_t)(n < (int)sizeof(buf) ? n : (int)sizeof(buf) - 1));
}

}

PupWatch::PupWatch(Player* const player, LineFn info, LineFn warn, LineFn send)
   : m_player(player)
   , m_info(std::move(info))
   , m_warn(std::move(warn))
   , m_send(std::move(send))
{
}

PupWatch::~PupWatch() = default;

bool PupWatch::Enabled()
{
   if (m_enabled >= 0)
      return m_enabled == 1;
   // Decided at the first watch: the VR backglass and the primitives' backglass flag exist once the player renders
   bool backGlass = m_player->m_pin3d.m_backGlass != nullptr;
   size_t primitives = 0;
   for (IEditable* const pe : m_player->m_ptable->m_vedit)
      if (pe->GetItemType() == ItemTypeEnum::eItemPrimitive && ((Primitive*)pe)->IsBackglass())
         ++primitives;
   const bool test = m_player->m_castcadeTestWatchPup;
   m_enabled = (test || (m_player->m_castcadeWatchPupOn && (backGlass || primitives > 0))) ? 1 : 0;
   const std::string where = PupFmt("%s, %zu primitive%s with the image backglassimage", backGlass ? "the VR backglass" : "no VR backglass", primitives, primitives == 1 ? "" : "s");
   if (test)
      m_info("pup: TEST: CASTCADE_TEST_WATCHPUP=1, a watch reads the pup ring and uploads the watched player's backglass to a texture whatever draws it (" + where + ")");
   else if (!m_player->m_castcadeWatchPupOn)
      m_info("pup: [Player] CastcadeWatchPUP = 0: a watch shows this PC's own backglass (" + where + ")");
   else if (m_enabled)
      m_info("pup: a watch shows the watched player's backglass in place of this PC's own (" + where + ")");
   else
      m_info("pup: nothing here draws a backglass (" + where + "): the pup ring is never read");
   return m_enabled == 1;
}

bool PupWatch::Control(const std::string& line)
{
   if (line != "pup" && line.rfind("pup ", 0) != 0)
      return false;
   const std::string arg = line.size() > 4 ? line.substr(4) : std::string();
   if (arg == "off")
   {
      m_info("control < pup off");
      if (m_showing)
         StopShowing("pup off");
      CloseRing("pup off");
      m_token.clear();
      return true;
   }
   if (!ringTokenValid(arg))
   {
      m_warn("control < '" + line.substr(0, 80) + "' (ignored: pup <token>, the token 1 to 64 of [A-Za-z0-9_-], or pup off)");
      return true;
   }
   if (arg == m_token)
      return true; // the same ring again (after a hello the companion says it once more): nothing changes
   m_info("control < pup " + arg + (m_token.empty() ? std::string() : " (it was " + m_token + ")"));
   if (m_showing)
      StopShowing("another pup ring");
   CloseRing("another pup ring");
   m_token = arg;
   m_nextOpen = 0;
   if (m_armed && Enabled())
      Open(ringNowUs(), false);
   return true;
}

void PupWatch::ConnectionStarted()
{
   if (m_token.empty())
      return;
   // The companion names its ring after each hello; a companion started since (another token) or one that has no pup
   // ring (an older one) must not leave this table reading the last one's
   if (m_showing)
      StopShowing("a new control connection");
   CloseRing("a new control connection");
   m_info("pup: ring " + m_token + " forgotten (a new control connection: the companion names it again)");
   m_token.clear();
}

void PupWatch::Open(const uint64_t now, const bool atBegin)
{
   if (m_ring || m_token.empty() || (!atBegin && (int64_t)(now - m_nextOpen) < 0))
      return;
   m_nextOpen = now + kOpenRetryUs;
   std::string why;
   bool missing = false;
   m_ring = RingConsumer::open("pup", m_token, why, missing);
   if (!m_ring)
   {
      if (m_lastOpenLog == 0 || (int64_t)(now - m_lastOpenLog) >= kOpenLogUs)
      {
         m_lastOpenLog = now;
         if (missing)
            m_info("pup: ring " + m_token + " is not there yet (" + why + "); looked for once a second while a watch lasts");
         else
            m_warn("pup: ring " + m_token + " cannot be read: " + why);
      }
      return;
   }
   // Nothing published before now is shown: it was the picture of whoever was up before this watch
   m_ring->skipToLatest();
   m_info(PupFmt("pup: ring %s open (%ux%u at most, producer pid %u, header %s, newest frame %lld skipped)", m_token.c_str(), m_ring->maxWidth(), m_ring->maxHeight(),
      m_ring->producerPid(), m_ring->writable() ? "writable" : "read-only", (long long)m_ring->latest()));
}

void PupWatch::CloseRing(const char* const why)
{
   if (!m_ring)
      return;
   m_info(PupFmt("pup: ring %s closed (%s): %lld frames taken, %lld skipped, %lld lapped", m_token.c_str(), why, (long long)m_ring->taken(), (long long)m_ring->skipped(),
      (long long)m_ring->lapped()));
   m_ring.reset();
}

void PupWatch::StopShowing(const char* const why)
{
   m_player->CastcadeDropWatchPup();
   if (m_showing)
   {
      m_showing = false;
      m_send("pup none");
      m_info(PupFmt("pup: the watched player's backglass is no longer shown (%s); this table's own is", why));
   }
}

void PupWatch::Begin()
{
   if (m_armed)
      return;
   m_armed = true;
   m_watchFrames = 0;
   m_lastFrameAt = 0;
   ++m_watches;
   if (!Enabled())
      return;
   if (m_ring)
   {
      if (!m_ring->producerAlive())
         CloseRing("its producer has not touched it for 3 s");
      else
         m_ring->skipToLatest(); // a frame published before this keyframe is the previous player's
   }
   Open(ringNowUs(), true);
}

void PupWatch::Frame()
{
   if (!m_armed || m_enabled != 1)
      return;
   const uint64_t now = ringNowUs();
   if (!m_ring)
      Open(now, false);
   if (m_ring && m_ring->latest() > m_ring->lastSeq())
   {
      uint32_t w = 0, h = 0;
      int64_t pts = 0;
      bool resized = false;
      const bool took = m_ring->takeInto(
         [this, &resized](const uint8_t* const src, const uint32_t fw, const uint32_t fh, const uint32_t stride)
         {
            BaseTexture* tex = m_player->m_castcadeWatchPup;
            if (tex && (tex->width() != fw || tex->height() != fh))
            {
               // Another size (another player's backglass): a texture of that size; the backglass gets its own
               // layout back meanwhile and takes this one's at its next frame
               m_player->CastcadeDropWatchPup();
               tex = nullptr;
            }
            if (!tex)
            {
               tex = new BaseTexture(fw, fh, BaseTexture::RGBA);
               m_player->m_castcadeWatchPup = tex;
               resized = true;
            }
            uint8_t* const dst = tex->data();
            for (uint32_t y = 0; y < fh; ++y)
               copy_bgra_rgba<true>((unsigned int*)(dst + (size_t)y * fw * 4), (const unsigned int*)(src + (size_t)y * stride), fw);
            return true;
         },
         w, h, pts);
      if (took)
      {
         BaseTexture* const tex = m_player->m_castcadeWatchPup;
         RenderDevice* const rd = m_player->m_pin3d.m_pd3dPrimaryDevice;
         rd->m_texMan.SetDirty(tex);
         // Desktop test: nothing draws the texture, so the upload a draw would make is made here
         if (m_player->m_castcadeTestWatchPup && !m_player->m_pin3d.m_backGlass)
            rd->m_texMan.LoadTexture(tex, SF_TRILINEAR, SA_CLAMP, SA_CLAMP, false);
         ++m_watchFrames;
         ++m_framesTotal;
         m_lastFrameAt = now;
         if (!m_showing || resized || w != m_width || h != m_height)
         {
            m_width = w;
            m_height = h;
            const bool first = !m_showing;
            m_showing = true;
            m_send(PupFmt("pup showing %ux%u", w, h));
            if (first)
               m_info(PupFmt("pup: the watched player's backglass is shown, %ux%u", w, h));
         }
      }
   }
   if (m_showing && (int64_t)(now - m_lastFrameAt) >= kStalledUs)
   {
      ++m_stalls;
      StopShowing("no picture for 3 s");
   }
   if (m_ring && !m_showing && !m_ring->producerAlive())
      CloseRing("its producer has not touched it for 3 s"); // looked for again once a second: a helper started since makes it anew
}

void PupWatch::End(const char* const why)
{
   if (!m_armed && !m_showing && !m_player->m_castcadeWatchPup)
      return;
   const bool armed = m_armed;
   m_armed = false;
   if (m_watchFrames > 0)
      ++m_watchesShown;
   StopShowing(why);
   m_player->CastcadeDropWatchPup(); // (StopShowing drops it too; also when it was never said to be shown)
   if (armed && m_enabled == 1)
      m_info(PupFmt("pup frames drawn %llu in this watch (%s)%s", (unsigned long long)m_watchFrames, why,
         m_token.empty() ? "; no pup ring named" : m_ring ? "" : PupFmt("; ring %s not open", m_token.c_str()).c_str()));
   m_watchFrames = 0;
}

std::string PupWatch::Summary() const
{
   return PupFmt("pup: %llu of %llu watches showed the watched player's backglass, %llu frames in all, %llu stopped for 3 s; frames with a watched backglass outside a watch: %llu",
      (unsigned long long)m_watchesShown, (unsigned long long)m_watches, (unsigned long long)m_framesTotal, (unsigned long long)m_stalls, (unsigned long long)m_framesOutside);
}

}
