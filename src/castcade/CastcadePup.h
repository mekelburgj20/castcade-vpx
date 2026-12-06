// license:GPLv3+

#pragma once

// Castcade (I11.5.2.2 and I11.5.2.5, docs/design/pup-video.md §3 and §7 in the castcade repo): while a match table
// watches another player, two pictures of that player's PC are sent to this PC as video tracks, and this PC's Castcade
// video helper writes each into a frame ring of its own (CastcadeFrameRing.h):
//   pup   the backglass window (their PuP backglass screen or B2S backglass): Player::m_castcadeWatchPup, drawn in
//         place of m_texPUP by the VR backglass (backGlass.cpp) and by every primitive whose image is "backglassimage"
//   dmd   the DMD window (a PuP DMD screen, dmddevice's Virtual DMD, FlexDMD's formDMD, a pygame DMD):
//         Player::m_castcadeWatchDmdVideo, drawn by the DMD flasher and the DMD textbox in place of both this PC's
//         captured DMD window (m_texdmd) and the streamed script DMD (m_castcadeWatchDmd, I11.5.1), as a captured
//         window is drawn (the full-colour "_ext" technique). Not VR only: the flasher and the textbox exist anywhere.
//         A flasher that has a DMD of its own (Flasher.DMDPixels, its m_texdmd) keeps it.
// One RingPicture per role; the role's name is its control word and the ring's role.
//
// The control lines (the match role's control connection, CastcadeStream.h), with <role> pup or dmd:
//   companion -> VPX   <role> <token>          this PC's ring is Local\castcade-video-<role>-<token> (1 to 64 of
//                                               [A-Za-z0-9_-]); sent after each hello, forgotten when the connection ends
//                      <role> off              there is no such ring: forget it
//   VPX -> companion   <role> showing <w>x<h>  the first picture of a watch was drawn (again after a <role> none, or
//                                               at another size)
//                      <role> none             a watch that showed one ended, or its pictures stopped for 3 s (this
//                                               table's own picture is back), or the ring was turned off
// Neither kind is a command in the sense of the control rules (only play, watch and quit are): every pup and dmd line
// of a read is applied, in its order, whatever command comes before or after it in that read (the companion sends the
// tokens right after it reads a hello, so they can share a read with a watch); they are taken out of the read before
// the last command is picked, and never answered with a state line.
//
// When: from the watched player's keyframe (MatchSession::BeforeKeyframe) to the end of the watch (LeaveWatch), and
// reset at a re-aim to the next player. The ring is opened when a watch begins and, while it is missing, tried again
// once a second; a frame published before the watch began is never shown (every frame up to the ring's newest at
// that moment counts as taken). Once per frame, on the render thread, when the ring's newest frame moved: that frame,
// and only it, goes into the texture (BGRA to RGBA, opaque), and the texture manager re-uploads it when it is next
// drawn. No newer frame: nothing changes (no frame at all in a watch: the picture is this table's own, or for the DMD
// what I11.5.1 shows). A ring that is never read blocks nothing: newest wins.
//
// Settings: [Player] CastcadeWatchPUP = 0 leaves the stock backglass, [Player] CastcadeWatchDMD = 0 the stock DMD
// (the script DMD rule of I11.5.1 and this picture both): no ring of that role is ever opened. A role runs only when
// something can draw its picture (pup: VR's backglass or a "backglassimage" primitive; dmd: a DMD flasher or a DMD
// textbox); CASTCADE_TEST_WATCHPUP=1 runs the backglass with nothing to draw it on (desktop tests): the texture is
// then uploaded to the GPU every frame it changed, so the test sees the ring read, the copy and the upload.

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

class Player;
class BaseTexture;

namespace castcade
{

class RingConsumer;

class RingPicture final
{
public:
   using LineFn = std::function<void(const std::string&)>;
   enum Role { PUP, DMD };
   RingPicture(const Role role, Player* const player, LineFn info, LineFn warn, LineFn send);
   ~RingPicture();

   // A control line. True when it is one of this role's (handled here, whatever it said); false: not one of ours.
   bool Control(const std::string& line);
   // A new control connection: the token of the last one is forgotten (the companion sends it after each hello).
   void ConnectionStarted();

   // The watched player's keyframe is being applied: the watch's pictures start here (a second call before End does nothing).
   void Begin();
   // Once per frame while the watch shows the other player's table (after Begin).
   void Frame();
   // The watch ends (why: for the log), or is re-aimed to the next player.
   void End(const char* const why);

   // This role's texture is set now (the match session counts frames that have one outside a watch: there must be none)
   bool HasTexture() const;
   // The session's summary line.
   std::string Summary() const;
   uint64_t m_framesOutside = 0;

private:
   BaseTexture*& Slot() const;
   void Drop();
   void Open(const uint64_t nowUsec, const bool atBegin);
   void CloseRing(const char* const why);
   void StopShowing(const char* const why);
   bool Enabled();

   const Role m_role;
   const char* const m_word;  // "pup" | "dmd": the control word and the ring's role
   const char* const m_what;  // "backglass" | "DMD": for the log
   Player* const m_player;
   const LineFn m_info, m_warn, m_send;

   std::string m_token;
   std::unique_ptr<RingConsumer> m_ring;
   uint64_t m_nextOpen = 0;
   uint64_t m_lastOpenLog = 0;
   int m_enabled = -1;        // -1: not decided yet (decided at the first watch, when the backglass and the parts exist)
   bool m_uploadSelf = false; // nothing draws the texture (CASTCADE_TEST_WATCHPUP on the desktop): upload it here

   bool m_armed = false;   // between Begin and End
   bool m_showing = false; // "<role> showing" was said and the texture is drawn
   uint64_t m_lastFrameAt = 0;
   uint64_t m_watchFrames = 0; // frames that went into the texture in this watch
   uint32_t m_width = 0, m_height = 0;

   // Whole session
   uint64_t m_watches = 0, m_watchesShown = 0, m_framesTotal = 0, m_stalls = 0;
};

}
