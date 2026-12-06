// license:GPLv3+

#pragma once

// Castcade (I11.5.2.2, docs/design/pup-video.md §3 in the castcade repo): while a match table watches another player,
// that player's backglass picture (their PuP backglass screen or B2S backglass, sent to this PC as a second video
// track and written by this PC's Castcade video helper into the "pup" frame ring, CastcadeFrameRing.h) is drawn in
// place of this PC's own backglass: Player::m_castcadeWatchPup, drawn by the VR backglass (backGlass.cpp) and by
// every primitive whose image is "backglassimage".
//
// The control lines (the match role's control connection, CastcadeStream.h):
//   companion -> VPX   pup <token>       this PC's pup ring is Local\castcade-video-pup-<token> (1 to 64 of
//                                         [A-Za-z0-9_-]); sent after each hello, forgotten when the connection ends
//                      pup off           there is no pup ring: forget it
//   VPX -> companion   pup showing <w>x<h>   the first picture of a watch was drawn (again after a pup none)
//                      pup none              a watch that showed one ended, or its pictures stopped for 3 s (the
//                                            table's own backglass is back), or the ring was turned off
// Neither kind is a command in the sense of the control rules (only play, watch and quit are): every pup line of a
// read is applied, in its order, whatever command comes before or after it in that read (the companion sends the token
// right after it reads a hello, so it can share a read with a watch); it is taken out of the read before the last
// command is picked, and never answered with a state line.
//
// When: from the watched player's keyframe (MatchSession::BeforeKeyframe) to the end of the watch (LeaveWatch), and
// reset at a re-aim to the next player. The ring is opened when a watch begins and, while it is missing, tried again
// once a second; a frame published before the watch began is never shown (every frame up to the ring's newest at
// that moment counts as taken). Once per frame, on the render thread, when the ring's newest frame moved: that frame,
// and only it, goes into the texture (BGRA to RGBA, opaque), and the texture manager re-uploads it when it is next
// drawn. No newer frame: nothing changes. A ring that is never read blocks nothing: newest wins.
//
// [Player] CastcadeWatchPUP = 0 leaves the stock picture (no ring is ever opened). The path runs only when something
// can draw the picture (VR's backglass, or a "backglassimage" primitive); CASTCADE_TEST_WATCHPUP=1 runs it with
// nothing to draw it on (desktop tests): the texture is then uploaded to the GPU every frame it changed, so the
// test sees the ring read, the copy and the upload, and the counts in the log.

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

class Player;

namespace castcade
{

class RingConsumer;

class PupWatch final
{
public:
   using LineFn = std::function<void(const std::string&)>;
   PupWatch(Player* const player, LineFn info, LineFn warn, LineFn send);
   ~PupWatch();

   // A control line. True when it is a pup line (handled here, whatever it said); false: not one of ours.
   bool Control(const std::string& line);
   // A new control connection: the token of the last one is forgotten (the companion sends it after each hello).
   void ConnectionStarted();

   // The watched player's keyframe is being applied: the watch's pictures start here (a second call before End does nothing).
   void Begin();
   // Once per frame while the watch shows the other player's table (after Begin).
   void Frame();
   // The watch ends (why: for the log), or is re-aimed to the next player.
   void End(const char* const why);

   // The session's summary line.
   std::string Summary() const;
   // Frames in which a watched picture existed while no watch did (must stay 0): counted by the match session.
   uint64_t m_framesOutside = 0;

private:
   void Open(const uint64_t nowUsec, const bool atBegin);
   void CloseRing(const char* const why);
   void StopShowing(const char* const why);
   bool Enabled();

   Player* const m_player;
   const LineFn m_info, m_warn, m_send;

   std::string m_token;
   std::unique_ptr<RingConsumer> m_ring;
   uint64_t m_nextOpen = 0;
   uint64_t m_lastOpenLog = 0;
   int m_enabled = -1; // -1: not decided yet (decided at the first watch, when the backglass and the primitives exist)
   bool m_offLogged = false;

   bool m_armed = false;   // between Begin and End
   bool m_showing = false; // "pup showing" was said and the texture is drawn
   uint64_t m_lastFrameAt = 0;
   uint64_t m_watchFrames = 0;   // frames that went into the texture in this watch
   uint32_t m_width = 0, m_height = 0;

   // Whole session
   uint64_t m_watches = 0, m_watchesShown = 0, m_framesTotal = 0, m_stalls = 0;
};

}
