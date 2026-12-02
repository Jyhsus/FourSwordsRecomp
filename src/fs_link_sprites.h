#pragma once
// fs_link_sprites.h — the picture of each seat on the Local play page
// (docs/DESIGN.md section 12): that player's Link, standing or walking on the
// spot, read from the cartridge dump the player chose (fs_link_portraits.h),
// and where that cannot be done the label P1 to P4 in the seat's colour.
// Nothing is written to disk.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "imgui.h"

#include "fs_link_portraits.h"

namespace fsr {

class LinkSprites {
public:
    // Reads the pictures from `rom` if the file's SHA-1 is `sha1` (lower-case hex).
    // Otherwise, or if it cannot be read, there is none; the reason goes to
    // stderr.
    void load(const std::filesystem::path& rom, std::string_view sha1);
    bool ready() const { return walk_.has_value(); }

    // The seat's picture in the box at `at`, feet at the bottom, as large as
    // fits with each of its pixels a whole number of screen pixels, none of them
    // smoothed: walking, the step of the time `now` (milliseconds), the same for
    // every seat; else standing, at the same size and in the same place. Without
    // pictures, the seat's label in `colour`.
    void draw(ImDrawList* draw, int seat, ImVec2 at, ImVec2 box, ImU32 colour,
              bool walking, std::uint64_t now) const;
    // Milliseconds until the walk's picture changes; 0 without pictures.
    std::uint64_t until_change(std::uint64_t now) const;

private:
    std::optional<portraits::Walk> walk_;
};

}  // namespace fsr
