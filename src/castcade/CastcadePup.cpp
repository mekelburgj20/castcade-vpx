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
constexpr int64_t kStalledUs = 3000000;     // a watch whose pictures stop this long shows the own picture again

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

RingPicture::RingPicture(const Role role, Player* const player, LineFn info, LineFn warn, LineFn send)
   : m_role(role)
   , m_word(role == PUP ? "pup" : "dmd")
   , m_what(role == PUP ? "backglass" : "DMD")
   , m_player(player)
   , m_info(std::move(info))
   , m_warn(std::move(warn))
   , m_send(std::move(send))
{
}

RingPicture::~RingPicture() = default;

BaseTexture*& RingPicture::Slot() const { return m_role == PUP ? m_player->m_castcadeWatchPup : m_player->m_castcadeWatchDmdVideo; }

bool RingPicture::HasTexture() const { return Slot() != nullptr; }

void RingPicture::Drop()
{
   if (m_role == PUP)
      m_player->CastcadeDropWatchPup();
   else
      m_player->CastcadeDropWatchDmdVideo();
}

bool RingPicture::Enabled()
{
   if (m_enabled >= 0)
      return m_enabled == 1;
   // Decided at the first watch: the VR backglass and the parts' render flags exist once the player renders
   std::string where;
   bool on = false, canDraw = false, test = false;
   const char* setting = "";
   if (m_role == PUP)
   {
      const bool backGlass = m_player->m_pin3d.m_backGlass != nullptr;
      size_t primitives = 0;
      for (IEditable* const pe : m_player->m_ptable->m_vedit)
         if (pe->GetItemType() == ItemTypeEnum::eItemPrimitive && ((Primitive*)pe)->IsBackglass())
            ++primitives;
      where = PupFmt("%s, %zu primitive%s with the image backglassimage", backGlass ? "the VR backglass" : "no VR backglass", primitives, primitives == 1 ? "" : "s");
      on = m_player->m_castcadeWatchPupOn;
      canDraw = backGlass || primitives > 0;
      test = m_player->m_castcadeTestWatchPup;
      m_uploadSelf = test && !backGlass;
      setting = "[Player] CastcadeWatchPUP = 0";
   }
   else
   {
      size_t flashers = 0, textboxes = 0;
      for (IEditable* const pe : m_player->m_ptable->m_vedit)
      {
         if (pe->GetItemType() == ItemTypeEnum::eItemFlasher && ((Flasher*)pe)->m_d.m_isDMD)
            ++flashers;
         else if (pe->GetItemType() == ItemTypeEnum::eItemTextbox
            && (((Textbox*)pe)->m_d.m_isDMD || StrStrI(((Textbox*)pe)->m_d.m_sztext.c_str(), "DMD") != nullptr)) // as Textbox::Render tells a DMD
            ++textboxes;
      }
      where = PupFmt("%zu DMD flasher%s, %zu DMD textbox%s", flashers, flashers == 1 ? "" : "s", textboxes, textboxes == 1 ? "" : "es");
      on = m_player->m_castcadeWatchDmdOn;
      canDraw = flashers + textboxes > 0;
      setting = "[Player] CastcadeWatchDMD = 0";
   }
   m_enabled = (test || (on && canDraw)) ? 1 : 0;
   if (test)
      m_info(PupFmt("%s: TEST: CASTCADE_TEST_WATCHPUP=1, a watch reads the %s ring and uploads the watched player's %s to a texture whatever draws it (", m_word, m_word, m_what) + where + ")");
   else if (!on)
      m_info(PupFmt("%s: %s: a watch shows this PC's own %s (", m_word, setting, m_what) + where + ")");
   else if (m_enabled)
      m_info(PupFmt("%s: a watch shows the watched player's %s in place of this PC's own (", m_word, m_what) + where + ")");
   else
      m_info(PupFmt("%s: nothing here draws a %s (", m_word, m_what) + where + PupFmt("): the %s ring is never read", m_word));
   return m_enabled == 1;
}

bool RingPicture::Control(const std::string& line)
{
   const std::string word = m_word;
   if (line != word && line.rfind(word + " ", 0) != 0)
      return false;
   const std::string arg = line.size() > 4 ? line.substr(4) : std::string();
   if (arg == "off")
   {
      m_info("control < " + word + " off");
      if (m_showing)
         StopShowing("off");
      CloseRing("off");
      m_token.clear();
      return true;
   }
   if (!ringTokenValid(arg))
   {
      m_warn("control < '" + line.substr(0, 80) + "' (ignored: " + word + " <token>, the token 1 to 64 of [A-Za-z0-9_-], or " + word + " off)");
      return true;
   }
   if (arg == m_token)
      return true; // the same ring again (after a hello the companion says it once more): nothing changes
   m_info("control < " + word + " " + arg + (m_token.empty() ? std::string() : " (it was " + m_token + ")"));
   if (m_showing)
      StopShowing("another ring");
   CloseRing("another ring");
   m_token = arg;
   m_nextOpen = 0;
   if (m_armed && Enabled())
      Open(ringNowUs(), false);
   return true;
}

void RingPicture::ConnectionStarted()
{
   if (m_token.empty())
      return;
   // The companion names its ring after each hello; a companion started since (another token) or one that has no
   // such ring (an older one) must not leave this table reading the last one's
   if (m_showing)
      StopShowing("a new control connection");
   CloseRing("a new control connection");
   m_info(std::string(m_word) + ": ring " + m_token + " forgotten (a new control connection: the companion names it again)");
   m_token.clear();
}

void RingPicture::Open(const uint64_t now, const bool atBegin)
{
   if (m_ring || m_token.empty() || (!atBegin && (int64_t)(now - m_nextOpen) < 0))
      return;
   m_nextOpen = now + kOpenRetryUs;
   std::string why;
   bool missing = false;
   m_ring = RingConsumer::open(m_word, m_token, why, missing);
   if (!m_ring)
   {
      if (m_lastOpenLog == 0 || (int64_t)(now - m_lastOpenLog) >= kOpenLogUs)
      {
         m_lastOpenLog = now;
         if (missing)
            m_info(std::string(m_word) + ": ring " + m_token + " is not there yet (" + why + "); looked for once a second while a watch lasts");
         else
            m_warn(std::string(m_word) + ": ring " + m_token + " cannot be read: " + why);
      }
      return;
   }
   // Nothing published before now is shown: it was the picture of whoever was up before this watch
   m_ring->skipToLatest();
   m_info(PupFmt("%s: ring %s open (%ux%u at most, producer pid %u, header %s, newest frame %lld skipped)", m_word, m_token.c_str(), m_ring->maxWidth(), m_ring->maxHeight(),
      m_ring->producerPid(), m_ring->writable() ? "writable" : "read-only", (long long)m_ring->latest()));
}

void RingPicture::CloseRing(const char* const why)
{
   if (!m_ring)
      return;
   m_info(PupFmt("%s: ring %s closed (%s): %lld frames taken, %lld skipped, %lld lapped", m_word, m_token.c_str(), why, (long long)m_ring->taken(), (long long)m_ring->skipped(),
      (long long)m_ring->lapped()));
   m_ring.reset();
}

void RingPicture::StopShowing(const char* const why)
{
   Drop();
   if (m_showing)
   {
      m_showing = false;
      m_send(std::string(m_word) + " none");
      m_info(PupFmt("%s: the watched player's %s is no longer shown (%s); this table's own is", m_word, m_what, why));
   }
}

void RingPicture::Begin()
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

void RingPicture::Frame()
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
            BaseTexture* tex = Slot();
            if (tex && (tex->width() != fw || tex->height() != fh))
            {
               // Another size (another player's window): a texture of that size (the backglass gets its own layout
               // back meanwhile and takes this one's at its next frame)
               Drop();
               tex = nullptr;
            }
            if (!tex)
            {
               tex = new BaseTexture(fw, fh, BaseTexture::RGBA);
               Slot() = tex;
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
         BaseTexture* const tex = Slot();
         RenderDevice* const rd = m_player->m_pin3d.m_pd3dPrimaryDevice;
         rd->m_texMan.SetDirty(tex);
         // Desktop test of the backglass: nothing draws the texture, so the upload a draw would make is made here
         if (m_uploadSelf)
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
            m_send(PupFmt("%s showing %ux%u", m_word, w, h));
            if (first)
               m_info(PupFmt("%s: the watched player's %s is shown, %ux%u", m_word, m_what, w, h));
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

void RingPicture::End(const char* const why)
{
   if (!m_armed && !m_showing && !HasTexture())
      return;
   const bool armed = m_armed;
   m_armed = false;
   if (m_watchFrames > 0)
      ++m_watchesShown;
   StopShowing(why);
   Drop(); // (StopShowing drops it too; also when it was never said to be shown)
   if (armed && m_enabled == 1)
      m_info(PupFmt("%s frames drawn %llu in this watch (%s)%s", m_word, (unsigned long long)m_watchFrames, why,
         m_token.empty() ? PupFmt("; no %s ring named", m_word).c_str() : m_ring ? "" : PupFmt("; ring %s not open", m_token.c_str()).c_str()));
   m_watchFrames = 0;
}

std::string RingPicture::Summary() const
{
   return PupFmt("%s: %llu of %llu watches showed the watched player's %s, %llu frames in all, %llu stopped for 3 s; frames with a watched %s outside a watch: %llu", m_word,
      (unsigned long long)m_watchesShown, (unsigned long long)m_watches, m_what, (unsigned long long)m_framesTotal, (unsigned long long)m_stalls, m_what,
      (unsigned long long)m_framesOutside);
}

}
