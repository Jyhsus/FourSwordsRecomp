#include "fs_link_sprites.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <vector>

#include "sha1.h"

namespace fsr {
namespace {

constexpr double kFramesPerSecond = 59.7275;   // the console's
constexpr std::size_t kLargestImage = 32u << 20;

// Where the cartridge's pictures cannot be read: the seat's label, P1 to P4, in
// its colour.
void draw_label(ImDrawList* draw, int seat, ImVec2 at, ImVec2 box, ImU32 colour) {
    const char text[3] = {'P', static_cast<char>('1' + seat), 0};
    ImFont* font = ImGui::GetFont();
    const float size = std::max(8.0f, std::min(box.x, box.y) * 0.5f);
    const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
    draw->AddText(font, size,
                  ImVec2(at.x + (box.x - extent.x) * 0.5f, at.y + (box.y - extent.y) * 0.5f),
                  colour, text);
}

}  // namespace

void LinkSprites::load(const std::filesystem::path& rom, std::string_view sha1) {
    walk_.reset();
    std::ifstream file(rom, std::ios::binary | std::ios::ate);
    if (!file) return;
    const std::streamoff size = file.tellg();
    if (size <= 0 || static_cast<std::size_t>(size) > kLargestImage) return;
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), size)) return;
    // The addresses are this cartridge's alone.
    if (gba::sha1(bytes.data(), bytes.size()).hex() != sha1) return;
    std::string why;
    walk_ = portraits::decode(bytes.data(), bytes.size(), &why);
    if (!walk_) std::fprintf(stderr, "[fsr] player pictures not read: %s\n", why.c_str());
}

void LinkSprites::draw(ImDrawList* draw, int seat, ImVec2 at, ImVec2 box, ImU32 colour,
                       bool walking, std::uint64_t now) const {
    if (seat < 0 || seat >= portraits::kSeats) return;
    if (!walk_) {
        draw_label(draw, seat, at, box, colour);
        return;
    }
    const portraits::Walk& walk = *walk_;
    const std::uint64_t frame = static_cast<std::uint64_t>(now * kFramesPerSecond / 1000.0);
    const std::vector<std::uint8_t>& pixels =
        walking ? walk.steps[walk.step_at(frame)].pixels : walk.standing;
    // The launcher lays out in logical units and the renderer scales them.
    const float screen = std::max(ImGui::GetIO().DisplayFramebufferScale.y, 0.01f);
    const int side = std::max(
        1, static_cast<int>(std::floor(std::min(box.x * screen / walk.width,
                                                box.y * screen / walk.height) +
                                       0.001f)));
    const float x0 = std::floor((at.x + box.x * 0.5f) * screen - side * walk.width * 0.5f + 0.5f);
    const float y0 = std::floor((at.y + box.y) * screen - side * walk.height + 0.5f);
    std::array<ImU32, 16> inks{};
    for (int i = 1; i < 16; ++i) {
        const std::uint32_t c = walk.palettes[seat][i];
        inks[i] = ImGui::GetColorU32(IM_COL32((c >> 16) & 255, (c >> 8) & 255, c & 255, 255));
    }
    for (int y = 0; y < walk.height; ++y) {
        for (int x = 0; x < walk.width;) {
            const std::uint8_t ink = pixels[static_cast<size_t>(y) * walk.width + x];
            // A run of one colour is one rectangle.
            int end = x + 1;
            while (end < walk.width &&
                   pixels[static_cast<size_t>(y) * walk.width + end] == ink) {
                ++end;
            }
            if (ink) {
                draw->AddRectFilled({(x0 + x * side) / screen, (y0 + y * side) / screen},
                                    {(x0 + end * side) / screen, (y0 + (y + 1) * side) / screen},
                                    inks[ink]);
            }
            x = end;
        }
    }
}

std::uint64_t LinkSprites::until_change(std::uint64_t now) const {
    if (!walk_) return 0;
    const double frames = now * kFramesPerSecond / 1000.0;
    const std::uint64_t frame = static_cast<std::uint64_t>(frames);
    unsigned left = 0;
    walk_->step_at(frame, &left);
    const double ahead = (static_cast<double>(frame + left) - frames) * 1000.0 / kFramesPerSecond;
    return std::max<std::uint64_t>(1, static_cast<std::uint64_t>(std::ceil(ahead)));
}

}  // namespace fsr
