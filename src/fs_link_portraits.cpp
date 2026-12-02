#include "fs_link_portraits.h"

#include <algorithm>
#include <climits>

namespace fsr::portraits {
namespace {

constexpr std::uint32_t kRomBase = 0x08000000;
// Far above what the walk needs; a table that asks for more is not the one expected.
constexpr unsigned kMostSteps = 64;
constexpr unsigned kMostPieces = 64;
constexpr int kLargestSide = 128;

// Reads that never leave the image: a bad address spoils `ok` and gives 0.
struct Rom {
    const std::uint8_t* bytes;
    std::size_t size;
    bool ok = true;

    std::uint8_t u8(std::uint64_t address) {
        if (address < kRomBase || address - kRomBase >= size) {
            ok = false;
            return 0;
        }
        return bytes[static_cast<std::size_t>(address - kRomBase)];
    }
    std::uint16_t u16(std::uint64_t a) {
        const unsigned low = u8(a);
        return static_cast<std::uint16_t>(low | (u8(a + 1) << 8));
    }
    std::uint32_t u32(std::uint64_t a) {
        const std::uint32_t low = u16(a);
        return low | (static_cast<std::uint32_t>(u16(a + 2)) << 16);
    }
};

struct Dot {
    int x, y;
    std::uint8_t colour;
};

// Width and height of a sprite piece by its shape (square, wide, tall) and size.
constexpr int kSizes[3][4][2] = {{{8, 8}, {16, 16}, {32, 32}, {64, 64}},
                                 {{16, 8}, {32, 8}, {32, 16}, {64, 32}},
                                 {{8, 16}, {8, 32}, {16, 32}, {32, 64}}};

// The opaque pixels of one frame, around the character's own position, from the
// piece on top to the one at the bottom.
bool compose(Rom& rom, std::uint32_t frame, std::vector<Dot>& dots, std::string& why) {
    const std::uint64_t entry = static_cast<std::uint64_t>(rom.u32(kFrameTables + 0x10)) + frame * 4;
    const unsigned count = rom.u16(entry);
    const unsigned first = rom.u16(entry + 2);
    const std::uint64_t tiles =
        static_cast<std::uint64_t>(kGraphics) + rom.u32(kFrameTables) + first * 32ull;
    const std::uint64_t frames =
        static_cast<std::uint64_t>(kPieceLists) + rom.u32(kPieceLists + kLinkSprite * 4);
    const std::uint64_t list =
        static_cast<std::uint64_t>(kPieceLists) + rom.u32(frames + frame * 4);
    const unsigned pieces = rom.u8(list);
    if (!rom.ok || count == 0 || pieces == 0 || pieces > kMostPieces) {
        why = "unexpected frame table";
        return false;
    }
    // Five bytes a piece: x, y, shape-size-flips-tile, tile, palette.
    for (unsigned i = 0; i < pieces; ++i) {
        const std::uint64_t at = list + 1 + i * 5ull;
        const int x = static_cast<std::int8_t>(rom.u8(at));
        const int y = static_cast<std::int8_t>(rom.u8(at + 1));
        const unsigned bits = rom.u8(at + 2);
        const unsigned tile = rom.u8(at + 3) | ((bits & 3u) << 8);
        const unsigned colours = rom.u8(at + 4);
        const unsigned shape = bits >> 6, size = (bits >> 4) & 3u;
        // A piece with a palette of its own would not be in the player's colours.
        if (!rom.ok || shape > 2 || (colours & 0x80u)) {
            why = "unexpected piece";
            return false;
        }
        const int w = kSizes[shape][size][0], h = kSizes[shape][size][1];
        if (tile + static_cast<unsigned>(w * h / 64) > count) {
            why = "piece outside its frame's tiles";
            return false;
        }
        const bool mirrored = bits & 4u, upside = bits & 8u;
        for (int py = 0; py < h; ++py) {
            for (int px = 0; px < w; ++px) {
                const int sx = mirrored ? w - 1 - px : px;
                const int sy = upside ? h - 1 - py : py;
                const std::uint64_t t = tile + static_cast<unsigned>(sy / 8 * (w / 8) + sx / 8);
                const std::uint8_t pair = rom.u8(tiles + t * 32 + (sy % 8) * 4 + (sx % 8) / 2);
                const std::uint8_t colour = (sx & 1) ? pair >> 4 : pair & 15;
                if (colour) dots.push_back({x + px, y + py, colour});
            }
        }
    }
    if (!rom.ok) why = "frame outside the image";
    return rom.ok;
}

std::uint32_t rgb(std::uint16_t colour) {
    const auto wide = [](unsigned v) { return (v << 3) | (v >> 2); };
    return (wide(colour & 31u) << 16) | (wide((colour >> 5) & 31u) << 8) |
           wide((colour >> 10) & 31u);
}

}  // namespace

unsigned Walk::length() const {
    unsigned total = 0;
    for (const Step& step : steps) total += step.frames;
    return total;
}

std::size_t Walk::step_at(std::uint64_t frame, unsigned* left) const {
    const unsigned total = length();
    unsigned at = total ? static_cast<unsigned>(frame % total) : 0;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        if (at < steps[i].frames) {
            if (left) *left = steps[i].frames - at;
            return i;
        }
        at -= steps[i].frames;
    }
    if (left) *left = 0;
    return 0;
}

std::optional<Walk> decode(const std::uint8_t* bytes, std::size_t size, std::string* why) {
    Rom rom{bytes, size};
    std::string reason;
    const auto fail = [&](const std::string& text) -> std::optional<Walk> {
        if (why) *why = text;
        return std::nullopt;
    };

    // The animation: four bytes a step (frame, time, settings, flags). The flag
    // 0x80 ends it, and the two bytes after it say how far back it goes on.
    const std::uint32_t list = rom.u32(kAnimations + kLinkSprite * 4);
    const std::uint32_t first = rom.u32(static_cast<std::uint64_t>(list) + kWalkDown * 4);
    std::vector<std::array<unsigned, 2>> animation;   // frame, time
    std::size_t repeats_from = 0;
    bool ended = false;
    for (unsigned i = 0; i < kMostSteps && rom.ok && !ended; ++i) {
        const std::uint64_t at = static_cast<std::uint64_t>(first) + i * 4ull;
        animation.push_back({rom.u8(at), rom.u8(at + 1)});
        if (animation.back()[1] == 0) return fail("animation step without a time");
        if (!(rom.u8(at + 3) & 0x80u)) continue;
        const int back = static_cast<std::int16_t>(rom.u16(at + 4));
        const int length = static_cast<int>(animation.size()) * 4;
        if (back <= 0 || back > length || back % 4) return fail("unexpected end of the animation");
        repeats_from = static_cast<std::size_t>((length - back) / 4);
        ended = true;
    }
    if (!rom.ok || !ended) return fail("animation not found");
    const std::uint32_t stand = rom.u32(static_cast<std::uint64_t>(list) + kStandDown * 4);
    const unsigned standing_frame = rom.u8(stand);
    if (!rom.ok) return fail("standing animation not found");

    // The walk's pictures and, last, the standing one, on one canvas.
    std::vector<unsigned> wanted;
    for (std::size_t i = repeats_from; i < animation.size(); ++i) {
        wanted.push_back(animation[i][0]);
    }
    wanted.push_back(standing_frame);
    std::vector<std::vector<Dot>> pictures;
    int left = INT_MAX, top = INT_MAX, right = INT_MIN, bottom = INT_MIN;
    for (const unsigned frame : wanted) {
        pictures.emplace_back();
        if (!compose(rom, frame, pictures.back(), reason)) return fail(reason);
        for (const Dot& dot : pictures.back()) {
            left = std::min(left, dot.x);
            top = std::min(top, dot.y);
            right = std::max(right, dot.x);
            bottom = std::max(bottom, dot.y);
        }
    }
    if (right < left || right - left >= kLargestSide || bottom - top >= kLargestSide) {
        return fail("unexpected picture size");
    }

    Walk walk;
    walk.width = right - left + 1;
    walk.height = bottom - top + 1;
    const auto paint = [&](const std::vector<Dot>& dots) {
        std::vector<std::uint8_t> pixels(
            static_cast<std::size_t>(walk.width) * walk.height, 0);
        // From the bottom piece up, so that the one on top is written last.
        for (auto dot = dots.rbegin(); dot != dots.rend(); ++dot) {
            pixels[static_cast<std::size_t>(dot->y - top) * walk.width + (dot->x - left)] =
                dot->colour;
        }
        return pixels;
    };
    for (std::size_t n = 0; n + 1 < pictures.size(); ++n) {
        walk.steps.push_back({paint(pictures[n]), animation[repeats_from + n][1]});
    }
    walk.standing = paint(pictures.back());
    for (int seat = 0; seat < kSeats; ++seat) {
        for (int i = 0; i < 16; ++i) {
            walk.palettes[seat][i] = rgb(rom.u16(kGraphics + seat * 32ull + i * 2));
        }
    }
    if (!rom.ok) return fail("colours outside the image");
    return walk;
}

}  // namespace fsr::portraits
