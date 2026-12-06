// license:GPLv3+

// castcade-pup-feed: a test producer of the "pup" or "dmd" frame ring (src/castcade/CastcadeFrameRing.h), standing in
// for the Castcade video helper that writes the watched player's backglass or DMD picture there (castcade repo,
// docs/design/pup-video.md §2 and §7). Writes a changing picture (a gradient that scrolls, a bar that sweeps, the frame
// number as a row of blocks) at a steady rate until it is told to stop. Not shipped: built beside build\Release.
//
//   castcade-pup-feed --token <token> [--role pup|dmd] [--width 1280] [--height 720] [--fps 24] [--seconds 0]
//                     [--parent <pid>] [--gap <at s>:<length s>[:<every s>]] [--quiet]
//
// --seconds 0: run until killed, or until the --parent process is gone. --gap: no frame (heartbeats only) from <at>
// seconds after the start for <length> seconds, and again every <every> seconds if given, to see a consumer's
// "stopped for 3 s". The ring's maximum is the
// frame size. Exit code 0; 2 for bad arguments; 3 when the ring cannot be made.
#include "CastcadeFrameRing.h"

#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace
{

void usage()
{
   std::fprintf(stderr, "usage: castcade-pup-feed --token <token> [--role pup|dmd] [--width 1280] [--height 720] [--fps 24] [--seconds 0] [--parent <pid>] [--gap <at>:<len>[:<every>]] [--quiet]\n");
}

void draw(uint8_t* const px, const uint32_t w, const uint32_t h, const uint64_t n)
{
   // BGRA, top-down. A diagonal gradient that scrolls one step a frame, a white bar that sweeps across, and the frame
   // number in binary as 24 blocks along the top (black/white), so a picture can be told from the one before.
   const uint32_t bar = (uint32_t)((n * 8) % w);
   for (uint32_t y = 0; y < h; ++y)
   {
      uint8_t* row = px + (size_t)y * w * 4;
      for (uint32_t x = 0; x < w; ++x)
      {
         uint8_t* p = row + (size_t)x * 4;
         const uint32_t v = x + y + (uint32_t)n * 4;
         p[0] = (uint8_t)(v & 0xff);              // B
         p[1] = (uint8_t)((v >> 1) & 0xff);       // G
         p[2] = (uint8_t)(255 - ((v >> 2) & 0xff)); // R
         p[3] = 255;
         if (x >= bar && x < bar + 16)
            p[0] = p[1] = p[2] = 255;
      }
   }
   const uint32_t block = w / 24 > 4 ? w / 24 : 4;
   for (uint32_t b = 0; b < 24 && (b + 1) * block <= w; ++b)
   {
      const uint8_t c = ((n >> (23 - b)) & 1) ? 255 : 0;
      for (uint32_t y = 0; y < block / 2 && y < h; ++y)
         for (uint32_t x = b * block; x < (b + 1) * block; ++x)
         {
            uint8_t* p = px + ((size_t)y * w + x) * 4;
            p[0] = p[1] = p[2] = c;
         }
   }
}

}

int main(int argc, char** argv)
{
   std::string token, role = "pup";
   uint32_t width = 1280, height = 720;
   double fps = 24, seconds = 0, gapAt = -1, gapLen = 0, gapEvery = 0;
   DWORD parent = 0;
   bool quiet = false;
   for (int i = 1; i < argc; ++i)
   {
      const std::string a = argv[i];
      const bool more = i + 1 < argc;
      if (a == "--token" && more) token = argv[++i];
      else if (a == "--role" && more) role = argv[++i];
      else if (a == "--width" && more) width = (uint32_t)std::strtoul(argv[++i], nullptr, 10);
      else if (a == "--height" && more) height = (uint32_t)std::strtoul(argv[++i], nullptr, 10);
      else if (a == "--fps" && more) fps = std::strtod(argv[++i], nullptr);
      else if (a == "--seconds" && more) seconds = std::strtod(argv[++i], nullptr);
      else if (a == "--parent" && more) parent = (DWORD)std::strtoul(argv[++i], nullptr, 10);
      else if (a == "--gap" && more)
      {
         const std::string g = argv[++i];
         const size_t c = g.find(':');
         if (c == std::string::npos) { usage(); return 2; }
         gapAt = std::strtod(g.substr(0, c).c_str(), nullptr);
         const std::string rest = g.substr(c + 1);
         const size_t c2 = rest.find(':');
         gapLen = std::strtod(rest.substr(0, c2).c_str(), nullptr);
         if (c2 != std::string::npos)
            gapEvery = std::strtod(rest.substr(c2 + 1).c_str(), nullptr);
         if (gapEvery > 0 && gapEvery <= gapLen) { usage(); return 2; }
      }
      else if (a == "--quiet") quiet = true;
      else { usage(); return 2; }
   }
   if (!castcade::ringTokenValid(token) || (role != "pup" && role != "dmd") || width < 16 || height < 16 || width > 4096 || height > 4096 || fps <= 0 || fps > 240)
   {
      usage();
      return 2;
   }
   std::string why;
   std::unique_ptr<castcade::RingProducer> ring = castcade::RingProducer::create(role.c_str(), token, width, height, why);
   if (!ring)
   {
      std::fprintf(stderr, "castcade-pup-feed: the ring cannot be made: %s\n", why.c_str());
      return 3;
   }
   HANDLE parentHandle = parent ? OpenProcess(SYNCHRONIZE, FALSE, parent) : nullptr;
   if (!quiet)
      std::printf("castcade-pup-feed: ring %s-%s, %ux%u, %.1f fps%s (pid %lu)\n", role.c_str(), token.c_str(), width, height, fps, ring->reused() ? ", adopted" : "", GetCurrentProcessId());
   std::fflush(stdout);
   timeBeginPeriod(1);
   const int64_t start = castcade::ringNowUs();
   const int64_t step = (int64_t)(1000000.0 / fps);
   int64_t next = start;
   uint64_t n = 0, gapped = 0;
   int64_t lastReport = start;
   for (;;)
   {
      const int64_t now = castcade::ringNowUs();
      const double t = (double)(now - start) / 1e6;
      if (seconds > 0 && t >= seconds)
         break;
      if (parentHandle && WaitForSingleObject(parentHandle, 0) == WAIT_OBJECT_0)
         break;
      if (now < next)
      {
         const int64_t ms = (next - now) / 1000;
         Sleep(ms > 1 ? (DWORD)(ms - 1) : 0);
         continue;
      }
      next += step;
      if (next < now) next = now + step; // behind (the PC was busy): no burst of catch-up frames
      double tg = t - gapAt;
      if (gapEvery > 0 && tg > 0)
         tg = std::fmod(tg, gapEvery);
      const bool inGap = gapAt >= 0 && t >= gapAt && tg < gapLen;
      if (inGap)
      {
         ++gapped;
         ring->heartbeat();
      }
      else if (uint8_t* px = ring->beginFrame(width, height))
      {
         draw(px, width, height, n);
         ring->endFrame(castcade::ringNowUs());
         ++n;
      }
      if (!quiet && now - lastReport >= 10000000)
      {
         lastReport = now;
         std::printf("castcade-pup-feed: %llu frames published, newest seq %lld\n", (unsigned long long)n, (long long)ring->published());
         std::fflush(stdout);
      }
   }
   timeEndPeriod(1);
   if (parentHandle)
      CloseHandle(parentHandle);
   if (!quiet)
      std::printf("castcade-pup-feed: done, %llu frames published (%llu frame times left out in the gap)\n", (unsigned long long)n, (unsigned long long)gapped);
   return 0;
}
