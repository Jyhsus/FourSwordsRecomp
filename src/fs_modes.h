#pragma once
// fs_modes.h — what the launcher offers (docs/DESIGN.md section 12). The local
// multiplayer beta offers local play only: Single player and Netplay show
// "Coming Soon", Mods answers with a notice and the launcher is never skipped.
// All stay built and wired as before; set these to true to bring them back. The
// command line (--slot, --no-launcher, the netplay flags) is not affected.

namespace fsr {

inline constexpr bool kSinglePlayerOffered = false;
inline constexpr bool kOnlineOffered = false;
inline constexpr bool kModsOffered = false;

}  // namespace fsr
