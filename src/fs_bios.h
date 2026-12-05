// fs_bios.h - the GBA BIOS built into the program (docs/DESIGN.md section 8.2).
//
// The default build links the recompiled code of a freely licensed replacement
// BIOS (third_party/cultofgba_bios, MIT) and carries its image, so the player
// supplies only the ROM. A -DFSR_FREE_BIOS=OFF build, the reference one, links
// the developer's own retail BIOS instead and has nothing built in.
#pragma once

#include <cstdint>
#include <span>

namespace fsr {

// The 16 KB image, or empty in a build that needs the player's own BIOS file.
std::span<const std::uint8_t> builtin_bios();

}  // namespace fsr
