#include "fs_motion.h"

#include <map>
#include <string>
#include <vector>

#include <SDL.h>

#include "imgui.h"
#include "imgui_internal.h"

#include "fs_tween.h"

namespace fsr::motion {
namespace {

// Seconds.
constexpr float kHighlight = 0.12f;     // the ring and the cards
constexpr float kPage = 0.17f;          // a page, and the tab underline
constexpr float kDialogOpen = 0.17f;    // Dear ImGui dims the page in as long
constexpr float kDialogClose = 0.15f;
// How far a page and a dialog travel while they fade, in layout units.
constexpr float kPageRise = 8.0f;
constexpr float kDialogRise = 10.0f;
// A new page is faintly there from its first frame: from nothing, it blinked.
constexpr float kPageFrom = 0.2f;

struct Look {
    float alpha = 1.0f;
    float dy = 0.0f;
};

ImU32 faded(ImU32 colour, float alpha) {
    const ImU32 a = (colour >> IM_COL32_A_SHIFT) & 0xFF;
    const ImU32 b = static_cast<ImU32>(static_cast<float>(a) * alpha + 0.5f);
    return (colour & ~IM_COL32_A_MASK) | (b << IM_COL32_A_SHIFT);
}

void restyle(ImDrawList* list, const Look& look) {
    if (look.alpha >= 1.0f && look.dy == 0.0f) return;
    for (ImDrawVert& v : list->VtxBuffer) {
        v.pos.y += look.dy;
        v.col = faded(v.col, look.alpha);
    }
}

// One window's drawing, kept to fade it away after it has closed.
struct Copy {
    std::vector<ImDrawCmd> commands;
    std::vector<ImDrawIdx> indices;
    std::vector<ImDrawVert> vertices;
};

Copy copy_of(const ImDrawList& list) {
    Copy copy;
    copy.commands.assign(list.CmdBuffer.begin(), list.CmdBuffer.end());
    copy.indices.assign(list.IdxBuffer.begin(), list.IdxBuffer.end());
    copy.vertices.assign(list.VtxBuffer.begin(), list.VtxBuffer.end());
    return copy;
}

void replay(ImDrawList* out, const Copy& copy, const Look& look) {
    constexpr unsigned kBatch = 3000;   // whole triangles, well inside 16 bits
    for (const ImDrawCmd& command : copy.commands) {
        if (command.UserCallback || command.ElemCount == 0) continue;
        out->PushClipRect(ImVec2(command.ClipRect.x, command.ClipRect.y + look.dy),
                          ImVec2(command.ClipRect.z, command.ClipRect.w + look.dy));
        out->PushTextureID(command.TextureId);
        for (unsigned done = 0; done < command.ElemCount; done += kBatch) {
            const unsigned count = ImMin(kBatch, command.ElemCount - done);
            out->PrimReserve(static_cast<int>(count), static_cast<int>(count));
            for (unsigned i = done; i < done + count; ++i) {
                const ImDrawVert& v =
                    copy.vertices[command.VtxOffset + copy.indices[command.IdxOffset + i]];
                out->PrimVtx(ImVec2(v.pos.x, v.pos.y + look.dy), v.uv, faded(v.col, look.alpha));
            }
        }
        out->PopTextureID();
        out->PopClipRect();
    }
}

bool shown(const ImGuiWindow* w) { return w && w->Active && !w->Hidden; }

// The dialog on top, if one is on screen.
ImGuiWindow* top_modal() {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    for (int i = g.OpenPopupStack.Size - 1; i >= 0; --i) {
        ImGuiWindow* w = g.OpenPopupStack[i].Window;
        if (shown(w) && (w->Flags & ImGuiWindowFlags_Modal)) return w;
    }
    return nullptr;
}

}  // namespace

// The launcher's loop waits up to 16 ms for an event before each frame, which
// with the wait for the display left a moving ring some 40 frames a second. An
// event of our own, which nothing else reads, makes the next wait return at once;
// the display then paces the frames.
void wake_loop() {
    static const Uint32 type = SDL_RegisterEvents(1);
    if (type == static_cast<Uint32>(-1)) return;
    SDL_Event event{};
    event.type = type;
    SDL_PushEvent(&event);
}

struct Motion::State {
    bool wake = true;
    // ---- this frame
    double now = 0.0;
    ImGuiWindow* root = nullptr;      // the launcher's window
    ImVec4 outline;                   // Dear ImGui's focus colour, put back at the end
    bool begun = false;
    bool focus_moving = false;        // the ring or a highlight is on its way

    // ---- the page
    int page = -1;
    double page_start = -1.0e9;

    // ---- the dialog on screen, and the one fading away
    ImGuiID dialog = 0;
    double dialog_start = 0.0;
    Look dialog_look;
    std::vector<Copy> dialog_copy;
    std::vector<Copy> ghost;
    Look ghost_from;
    double ghost_start = -1.0e9;

    // ---- the focus ring
    tween::Glide ring;
    bool ring_placed = false;         // it has somewhere to glide from
    bool snap_next = false;           // the page changed under it
    ImGuiID ring_item = 0;
    ImGuiID ring_layer = 0;           // the window or dialog it belongs to
    float ring_alpha = 0.0f;
    ImGuiID own_item = 0;             // an item with a mark of its own

    // ---- cards and the tab underline
    struct Light {
        float value = 0.0f;
        int frame = -2;
    };
    std::map<std::string, Light> lights;
    tween::Glide line;
    int line_tab = -1;

    void dialogs();
    void draw_ring(float page_alpha, float page_dy);
};

Motion::Motion(bool wake) : state_(std::make_unique<State>()) { state_->wake = wake; }
Motion::~Motion() = default;

void Motion::begin() {
    State& s = *state_;
    s.now = ImGui::GetTime();
    s.root = ImGui::GetCurrentWindow()->RootWindow;
    ImVec4& outline = ImGui::GetStyle().Colors[ImGuiCol_NavCursor];
    s.outline = outline;
    outline.w = 0.0f;
    s.own_item = 0;
    s.focus_moving = false;
    s.begun = true;
}

void Motion::page(int key) {
    State& s = *state_;
    if (s.page == key) return;
    if (s.page >= 0) {   // not as the launcher opens
        s.page_start = s.now;
        s.snap_next = true;
    }
    s.page = key;
}

float Motion::highlight(const char* name, bool on) {
    State::Light& light = state_->lights[name];
    const int frame = ImGui::GetFrameCount();
    const float target = on ? 1.0f : 0.0f;
    // One that was off screen comes back as it should be.
    light.value = light.frame == frame - 1
                      ? tween::approach(light.value, target, ImGui::GetIO().DeltaTime, kHighlight)
                      : target;
    light.frame = frame;
    if (light.value != target) state_->focus_moving = true;
    return light.value;
}

void Motion::own_mark() { state_->own_item = ImGui::GetItemID(); }

float Motion::underline(int tab, float x) {
    State& s = *state_;
    const tween::Box to{x, 0.0f, x, 0.0f};
    if (s.line_tab < 0) {
        s.line.snap(to);
    } else if (s.line_tab != tab) {
        s.line.aim(to, s.now, kPage);
    } else {
        s.line.follow(to);
    }
    s.line_tab = tab;
    return s.line.at(s.now, kPage).x0;
}

void Motion::State::dialogs() {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiWindow* modal = top_modal();
    const ImGuiID id = modal ? modal->ID : 0;

    if (dialog && id != dialog && !dialog_copy.empty()) {   // it has closed
        ghost = std::move(dialog_copy);
        ghost_from = dialog_look;
        ghost_start = now;
    }
    if (id != dialog) {
        dialog = id;
        dialog_start = now;
        dialog_copy.clear();
    }

    if (modal) {
        ghost.clear();   // only the latest dialog is ever drawn
        const float t = tween::progress(now, dialog_start, kDialogOpen);
        dialog_look = Look{t, (1.0f - t) * kDialogRise};
        dialog_copy.clear();
        for (ImGuiWindow* w : g.Windows) {
            const bool part = w == modal || ((w->Flags & ImGuiWindowFlags_ChildWindow) &&
                                             w->RootWindow == modal);
            if (!part || !shown(w)) continue;
            dialog_copy.push_back(copy_of(*w->DrawList));
            restyle(w->DrawList, dialog_look);
        }
        return;
    }

    if (ghost.empty()) return;
    const float t = tween::progress(now, ghost_start, kDialogClose);
    if (t >= 1.0f) {
        ghost.clear();
        return;
    }
    ImDrawList* out = ImGui::GetForegroundDrawList();
    const ImGuiViewport* view = ImGui::GetMainViewport();
    ImVec4 dim = ImGui::GetStyle().Colors[ImGuiCol_ModalWindowDimBg];
    dim.w *= ghost_from.alpha * (1.0f - t);
    out->AddRectFilled(view->Pos, ImVec2(view->Pos.x + view->Size.x, view->Pos.y + view->Size.y),
                       ImGui::ColorConvertFloat4ToU32(dim));
    const Look look{ghost_from.alpha * (1.0f - t), ghost_from.dy + t * kDialogRise};
    for (const Copy& copy : ghost) replay(out, copy, look);
}

void Motion::State::draw_ring(float page_alpha, float page_dy) {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiWindow* window = g.NavWindow;
    if (!g.NavCursorVisible || !g.NavId || !g.NavIdIsAlive || !shown(window)) {
        ring_placed = false;
        ring_alpha = 0.0f;
        return;
    }
    const ImRect item = ImGui::WindowRectRelToAbs(window, window->NavRectRel[g.NavLayer]);
    constexpr float kGap = 3.0f;
    const tween::Box to{item.Min.x - kGap, item.Min.y - kGap, item.Max.x + kGap,
                        item.Max.y + kGap};
    const ImGuiID layer = window->RootWindow->ID;
    if (!ring_placed || layer != ring_layer || (g.NavId != ring_item && snap_next)) {
        // Nothing to glide from: another dialog or page. It fades in instead.
        ring.snap(to);
        ring_alpha = 0.0f;
        snap_next = false;
    } else if (g.NavId != ring_item) {
        ring.aim(to, now, kHighlight);
    } else {
        ring.follow(to);
    }
    ring_placed = true;
    ring_item = g.NavId;
    ring_layer = layer;
    const float wanted = g.NavId == own_item ? 0.0f : 1.0f;
    ring_alpha = tween::approach(ring_alpha, wanted, g.IO.DeltaTime, kHighlight);
    if (ring.moving(now, kHighlight) || ring_alpha != wanted) focus_moving = true;

    // In the focused window's own list, so dialogs stay above the page's ring.
    Look look{ring_alpha, 0.0f};
    if (window->RootWindow == root) {
        if (window != root) look = Look{ring_alpha * page_alpha, page_dy};
    } else if (window->RootWindow->ID == dialog) {
        look = Look{ring_alpha * dialog_look.alpha, dialog_look.dy};
    }
    if (look.alpha <= 0.0f) return;
    const tween::Box box = ring.at(now, kHighlight);
    constexpr float kSlack = 8.0f;   // the ring reaches past its item
    ImDrawList* out = window->DrawList;
    const ImRect& visible = window->InnerClipRect;
    out->PushClipRect(ImVec2(visible.Min.x - kSlack, visible.Min.y - kSlack),
                      ImVec2(visible.Max.x + kSlack, visible.Max.y + kSlack), false);
    out->PushTextureID(g.IO.Fonts->TexID);
    out->AddRect(ImVec2(box.x0, box.y0 + look.dy), ImVec2(box.x1, box.y1 + look.dy),
                 faded(ImGui::ColorConvertFloat4ToU32(outline), look.alpha),
                 g.Style.FrameRounding + kGap, 0, 2.5f);
    out->PopTextureID();
    out->PopClipRect();
}

void Motion::end() {
    State& s = *state_;
    if (!s.begun) return;
    s.begun = false;

    const float t = tween::progress(s.now, s.page_start, kPage);
    const Look page{kPageFrom + (1.0f - kPageFrom) * t, (1.0f - t) * kPageRise};
    // The page and the footer are child windows; the header, drawn straight in
    // the launcher's window, stays put.
    for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows) {
        if (w != s.root && w->RootWindow == s.root && (w->Flags & ImGuiWindowFlags_ChildWindow) &&
            shown(w)) {
            restyle(w->DrawList, page);
        }
    }
    s.dialogs();
    s.draw_ring(page.alpha, page.dy);
    if (s.focus_moving && s.wake) wake_loop();
    ImGui::GetStyle().Colors[ImGuiCol_NavCursor] = s.outline;
}

}  // namespace fsr::motion
