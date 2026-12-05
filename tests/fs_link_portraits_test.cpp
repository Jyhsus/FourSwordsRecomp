// fs_link_portraits on an invented cartridge image: every table and pixel here is
// made up. ctest --test-dir build -R fs_link_portraits
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "fs_link_portraits.h"

namespace {

using namespace fsr::portraits;

int failures = 0;
#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            std::printf("line %d: %s\n", __LINE__, #condition);             \
            ++failures;                                                     \
        }                                                                   \
    } while (0)

struct Image {
    std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(8u << 20, 0);
    void u8(std::uint32_t address, unsigned v) {
        bytes.at(address - 0x08000000u) = static_cast<std::uint8_t>(v);
    }
    void u16(std::uint32_t a, unsigned v) {
        u8(a, v);
        u8(a + 1, v >> 8);
    }
    void u32(std::uint32_t a, std::uint32_t v) {
        u16(a, v);
        u16(a + 2, v >> 16);
    }
};

constexpr std::uint32_t kAnim = 0x08100000, kEntries = 0x08100100, kFrames = 0x08200000;
constexpr std::uint32_t kStanding = 0x08100200;
constexpr std::uint32_t kTileOffset = 0x1000;
// Piece list addresses, as offsets from the lists' base.
constexpr std::uint32_t kListTable = 0x100, kListA = 0x200, kListB = 0x300, kListC = 0x400;

// A walk of three animation steps: the first is shown once, then frames 1 and 2
// repeat. Frame 1 is one 8x8 piece; frame 2 is that piece mirrored, and a second
// one under it. Standing is frame 3, one piece further down and to the right.
Image invented() {
    Image image;
    image.u32(kAnimations, kAnim);
    image.u32(kAnim + kWalkDown * 4, kEntries);
    const unsigned steps[3][4] = {{0, 9, 0, 0}, {1, 3, 0, 0}, {2, 5, 0, 0x80}};
    for (int i = 0; i < 3; ++i) {
        for (int k = 0; k < 4; ++k) image.u8(kEntries + i * 4 + k, steps[i][k]);
    }
    image.u16(kEntries + 12, 8);   // back two steps
    image.u32(kAnim + kStandDown * 4, kStanding);
    image.u8(kStanding, 3);        // its first frame
    image.u8(kStanding + 1, 9);

    image.u32(kFrameTables, kTileOffset);
    image.u32(kFrameTables + 0x10, kFrames);
    image.u16(kFrames + 4, 1);     // frame 1: one tile, the first
    image.u16(kFrames + 6, 0);
    image.u16(kFrames + 8, 2);     // frame 2: two tiles, from the second
    image.u16(kFrames + 10, 1);
    image.u16(kFrames + 12, 1);    // frame 3: one tile, the fourth
    image.u16(kFrames + 14, 3);
    const std::uint32_t tiles = kGraphics + kTileOffset;
    image.u8(tiles + 96, 0x06);            // tile 3: colour 6 at the top left
    image.u8(tiles, 0x21);                 // tile 0: colours 1 and 2 at the top left
    image.u8(tiles + 32, 0x03);            // tile 1: colour 3 at the top left
    image.u8(tiles + 64 + 31, 0x40);       // tile 2: colour 4 at the bottom right
    image.u8(tiles + 64 + 3, 0x50);        // tile 2: colour 5 at the top right

    image.u32(kPieceLists + kLinkSprite * 4, kListTable);
    image.u32(kPieceLists + kListTable + 4, kListA);
    image.u32(kPieceLists + kListTable + 8, kListB);
    image.u32(kPieceLists + kListTable + 12, kListC);
    const unsigned c[] = {1, 0xFE, 0xFA, 0x00, 0x00, 0x00};   // x -2, y -6
    for (unsigned i = 0; i < sizeof(c) / sizeof(c[0]); ++i) image.u8(kPieceLists + kListC + i, c[i]);
    const unsigned a[] = {1, /* x */ 0xFC, /* y */ 0xF8, 0x00, 0x00, 0x00};
    for (unsigned i = 0; i < sizeof(a) / sizeof(a[0]); ++i) image.u8(kPieceLists + kListA + i, a[i]);
    const unsigned b[] = {2, 0xFC, 0xF8, 0x04, 0x00, 0x00,   // mirrored, tile 0 of the frame
                          0xFC, 0xF8, 0x00, 0x01, 0x00};     // the same place, underneath
    for (unsigned i = 0; i < sizeof(b) / sizeof(b[0]); ++i) image.u8(kPieceLists + kListB + i, b[i]);

    for (int seat = 0; seat < kSeats; ++seat) {
        image.u16(kGraphics + seat * 32 + 2, 31u << (seat < 3 ? seat * 5 : 0));
    }
    return image;
}

bool refused(const Image& image) {
    std::string why;
    return !decode(image.bytes.data(), image.bytes.size(), &why) && !why.empty();
}

}  // namespace

int main() {
    const Image good = invented();
    std::string why;
    const auto walk = decode(good.bytes.data(), good.bytes.size(), &why);
    CHECK(walk);
    if (!walk) {
        std::printf("%s\n", why.c_str());
        return 1;
    }
    // The step shown once is left out; the rest keep their times.
    CHECK(walk->steps.size() == 2);
    CHECK(walk->steps[0].frames == 3 && walk->steps[1].frames == 5);
    CHECK(walk->length() == 8);
    // All pictures share a canvas cut to what is opaque: x -4..3, y -8..-1.
    CHECK(walk->width == 8 && walk->height == 8);
    const auto at = [&](int step, int x, int y) {
        return walk->steps[step].pixels[y * walk->width + x];
    };
    CHECK(at(0, 0, 0) == 1 && at(0, 1, 0) == 2);
    CHECK(at(1, 7, 0) == 3);   // frame 2s first tile, mirrored, over colour 5
    CHECK(at(1, 7, 7) == 4);                       // frame 2's second tile shows below
    CHECK(at(1, 0, 0) == 0);
    // The standing picture is the standing animation's frame, in its own place.
    CHECK(walk->standing.size() == 64);
    CHECK(walk->standing[2 * 8 + 2] == 6);
    CHECK(walk->standing[0] == 0);

    unsigned left = 0;
    CHECK(walk->step_at(0, &left) == 0 && left == 3);
    CHECK(walk->step_at(2, &left) == 0 && left == 1);
    CHECK(walk->step_at(3, &left) == 1 && left == 5);
    CHECK(walk->step_at(8 * 1000 + 7, &left) == 1 && left == 1);

    CHECK(walk->palettes[0][1] == 0xFF0000);
    CHECK(walk->palettes[1][1] == 0x00FF00);
    CHECK(walk->palettes[2][1] == 0x0000FF);

    // What does not look as expected is refused, never read past the image.
    CHECK(refused(Image{}));
    CHECK(!decode(nullptr, 0, nullptr));
    {
        Image cut = good;
        cut.bytes.resize(kPieceLists - 0x08000000u);
        CHECK(refused(cut));
    }
    {
        Image image = good;
        image.u16(kEntries + 12, 40);   // back past the first step
        CHECK(refused(image));
    }
    {
        Image image = good;
        image.u8(kEntries + 11, 0);     // no end
        CHECK(refused(image));
    }
    {
        Image image = good;
        image.u8(kEntries + 5, 0);      // a step without a time
        CHECK(refused(image));
    }
    {
        Image image = good;
        image.u32(kAnim + kWalkDown * 4, 0xFFFFFFF0u);
        CHECK(refused(image));
    }
    {
        Image image = good;
        image.u32(kAnim + kStandDown * 4, 0xFFFFFFF0u);
        CHECK(refused(image));
    }
    {
        Image image = good;
        image.u8(kStanding, 4);   // a frame that is not there
        CHECK(refused(image));
    }
    {
        Image image = good;
        image.u8(kPieceLists + kListA + 5, 0x80);   // a palette of its own
        CHECK(refused(image));
    }
    {
        Image image = good;
        image.u8(kPieceLists + kListA + 4, 1);      // a tile the frame does not have
        CHECK(refused(image));
    }
    {
        Image image = good;
        image.u8(kPieceLists + kListA, 200);        // too many pieces
        CHECK(refused(image));
    }

    if (failures) return 1;
    std::printf("fs_link_portraits: ok\n");
    return 0;
}
