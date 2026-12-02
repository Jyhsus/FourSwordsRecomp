#pragma once
// fs_link_portraits.h — the four players' Links facing the viewer, standing and
// walking, read from the player's own USA cartridge dump for the Local play page
// (docs/DESIGN.md section 12). Nothing of the game is in the program or in a
// package: only the addresses of the cartridge's own tables, which are followed
// as the game follows them (animation steps, each frame's tiles, the pieces of
// each frame and the four players' colours).

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fsr::portraits {

inline constexpr int kSeats = 4;

// Where the USA cartridge keeps them, as the console sees the addresses. Found
// 30 Nov 2026 (docs/DESIGN.md section 12).
inline constexpr std::uint32_t kAnimations = 0x08003228;   // per sprite, then per animation
inline constexpr std::uint32_t kFrameTables = 0x080034E8;  // tile offset; +0x10, frame table
inline constexpr std::uint32_t kGraphics = 0x0844DD74;     // starts with the players' palettes
inline constexpr std::uint32_t kPieceLists = 0x0862F52C;   // per sprite, then per frame
inline constexpr std::uint32_t kLinkSprite = 0;
inline constexpr std::uint32_t kWalkDown = 6;              // its walk facing the viewer
inline constexpr std::uint32_t kStandDown = 2;             // standing, facing the viewer

// One picture of the walk: a colour number per pixel, 0 transparent, and how
// long it stays.
struct Step {
    std::vector<std::uint8_t> pixels;
    unsigned frames = 0;   // game frames it stays
};

struct Walk {
    int width = 0, height = 0;   // of every picture; the feet keep their place
    std::array<std::array<std::uint32_t, 16>, kSeats> palettes{};   // 0xRRGGBB
    std::vector<Step> steps;     // the part the game repeats
    // The first picture of the standing animation, in which the game goes on to
    // blink; only that one is read.
    std::vector<std::uint8_t> standing;

    unsigned length() const;     // game frames of one repetition
    // The step shown at a game frame, counted from any origin, and how many
    // frames are left of it, this one included.
    std::size_t step_at(std::uint64_t frame, unsigned* left = nullptr) const;
};

// The pictures in a cartridge image. Empty, with the reason in `why`, when the image
// does not hold what is expected; nothing past `size` is read.
std::optional<Walk> decode(const std::uint8_t* rom, std::size_t size, std::string* why = nullptr);

}  // namespace fsr::portraits
