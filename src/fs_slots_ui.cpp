#include "fs_slots_ui.h"

#include <SDL.h>
#include <SDL_opengl.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl2.h"
#include "launcher_theme.h"

#include "fs_gl_notice.h"
#include "fs_modes.h"
#include "fs_save.h"
#include "fs_ui_prefs.h"

// The cartridge's own "CHOOSE A FILE" is skipped (--slot), so this screen is
// where files are made and named. The name rules are the game's: 1 to 6
// characters from the "ENTER A NAME" grid (fs_save::valid_name).

namespace fsr {
namespace {

using save::Image;
using ui::tr;

constexpr int kStay = kSlotScreenStay;

ImVec4 color(const LngColor& c) { return ImVec4(c.r, c.g, c.b, c.a); }

void apply_theme(const LauncherTheme& t) {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 0.0f;
    style.ChildRounding = t.radius_lg;
    style.FrameRounding = t.radius_sm;
    style.PopupRounding = t.radius_lg;
    style.GrabRounding = t.radius_sm;
    style.FramePadding = ImVec2(12.0f, 7.0f);
    style.ItemSpacing = ImVec2(10.0f, 10.0f);
    style.WindowPadding = ImVec2(24.0f, 20.0f);
    ImVec4* c = style.Colors;
    c[ImGuiCol_WindowBg] = color(t.background);
    c[ImGuiCol_ChildBg] = color(t.panel);
    c[ImGuiCol_PopupBg] = color(t.background2);
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.6f);
    c[ImGuiCol_Border] = color(t.border);
    c[ImGuiCol_Text] = color(t.text);
    c[ImGuiCol_TextDisabled] = color(t.text_muted);
    c[ImGuiCol_Button] = color(t.control);
    c[ImGuiCol_ButtonHovered] = color(t.control_hovered);
    c[ImGuiCol_ButtonActive] = color(t.accent_dim);
    c[ImGuiCol_FrameBg] = color(t.control);
    c[ImGuiCol_FrameBgHovered] = color(t.control_hovered);
    c[ImGuiCol_FrameBgActive] = color(t.control_hovered);
    c[ImGuiCol_TitleBgActive] = color(t.panel);
    c[ImGuiCol_NavCursor] = color(t.focus_ring);
    c[ImGuiCol_TextSelectedBg] = color(t.accent_dim);
}

std::size_t codepoints(const char* s) {
    std::size_t n = 0;
    for (; *s; ++s) n += (static_cast<unsigned char>(*s) & 0xC0) != 0x80;
    return n;
}

// Cuts a NUL-terminated UTF-8 buffer to at most `max` code points.
void truncate_codepoints(char* s, std::size_t max) {
    std::size_t n = 0;
    for (char* p = s; *p; ++p) {
        if ((static_cast<unsigned char>(*p) & 0xC0) != 0x80 && n++ == max) {
            *p = '\0';
            return;
        }
    }
}

void pop_last_codepoint(char* s) {
    std::size_t len = std::strlen(s);
    while (len > 0 && (static_cast<unsigned char>(s[len - 1]) & 0xC0) == 0x80) --len;
    if (len > 0) s[len - 1] = '\0';
}

// A labelled drop-down over a bool: items[0] is false, items[1] is true.
void choice_row(const char* label, float column, const char* const (&items)[2], bool& value) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(column);
    ImGui::SetNextItemWidth(340.0f);
    ImGui::PushID(label);
    int chosen = value ? 1 : 0;
    if (ImGui::Combo("##choice", &chosen, items, 2)) value = chosen == 1;
    ImGui::PopID();
}

// Warnings and confirmations, readable on a dark and on a light background.
bool light_background() {
    const ImVec4 bg = ImGui::GetStyle().Colors[ImGuiCol_PopupBg];
    return bg.x + bg.y + bg.z > 1.5f;
}
ImVec4 warn_colour() {
    return light_background() ? ImVec4(0.55f, 0.34f, 0.0f, 1.0f) : ImVec4(1.0f, 0.8f, 0.4f, 1.0f);
}
ImVec4 good_colour() {
    return light_background() ? ImVec4(0.08f, 0.42f, 0.24f, 1.0f) : ImVec4(0.55f, 1.0f, 0.6f, 1.0f);
}
ImVec4 error_colour() {
    return light_background() ? ImVec4(0.66f, 0.13f, 0.08f, 1.0f) : ImVec4(1.0f, 0.55f, 0.45f, 1.0f);
}

// Typed characters that are not on the grid never reach the buffer.
int grid_filter(ImGuiInputTextCallbackData* data) {
    // Every grid character is below U+0800: one or two UTF-8 bytes.
    const unsigned c = data->EventChar;
    if (c >= 0x800) return 1;
    const char utf8[3] = {
        static_cast<char>(c < 0x80 ? c : 0xC0 | (c >> 6)),
        static_cast<char>(c < 0x80 ? 0 : 0x80 | (c & 0x3F)), 0};
    return save::valid_name(utf8) ? 0 : 1;
}

std::string sdl_base_path() {
    char* base = SDL_GetBasePath();
    std::string out = base ? base : "";
    SDL_free(base);
    return out;
}

}  // namespace

class SlotScreenImpl {
public:
    explicit SlotScreenImpl(const SlotScreen& s) : paths_(s), local_(s.local) { reload(); }
    ~SlotScreenImpl() {
        for (SDL_GameController* pad : probes_) SDL_GameControllerClose(pad);
    }

    // One frame of the screen's own window; returns a slot or a kSlotScreen
    // code once chosen, else kStay.
    int draw(const ImFont* title_font);
    // The same files inside the launcher's window (SlotPanel).
    int draw_embedded(bool can_play);
    void open_local();
    void reopen_local();
    // True while `button` of that controller is held; any button for -1.
    bool pad_pressed(const LocalPad& pad, int button = -1);

    LocalPlan& local() { return local_; }
    const std::array<save::Slot, save::kFileCount>& slots() const { return slots_; }
    bool broken() const { return books_[0].broken; }   // the cartridge's .sav
    // Why the files cannot be written where they live (folder and reason), or "".
    const std::string& folder_problem() const { return folder_problem_; }
    const std::filesystem::path& save_path() const { return paths_.save_path; }
    void reload();
    // Keyboard and pad focus on the first file when the rows are next drawn.
    void focus_first() { focus_first_ = true; }

private:
    // The slot rows; returns the dialog to open, or nullptr.
    const char* slot_rows(int& result, bool can_play);
    void dialogs(const char* open_popup);
    // Escape or the pad's B for the dialog on top: not while one of its lists
    // is open, since that press closes the list.
    bool cancel_pressed() const;
    void note_open_list();
    bool edit(bool (Image::*op)(int, std::string_view, std::string*), int slot,
              const std::string& name);
    bool erase(int slot);
    bool store(Image& image, const std::filesystem::path& path);
    // Which .sav holds which files, under the rows.
    std::string where_files_are() const;
    void recovery_notice() const;
    void name_popup();
    void erase_popup();
    int multiplayer_popup();
    void default_local_plan();

    SlotScreen paths_;
    struct Book {
        std::optional<Image> image;   // empty when there is no .sav yet
        bool broken = false;          // a .sav that fs_save cannot read
    };
    Book books_[2];   // the cartridge's .sav, and the 4th file's (fs_save.h)
    std::array<save::Slot, save::kFileCount> slots_{};
    unsigned recovered_ = 0;       // bit N: file N + 1 (save::Image::recovered_files)
    std::string error_;
    std::string folder_problem_;   // save::can_write_beside, read again with the files
    // The line that tells the player the folder and the reason, when there is one.
    void folder_notice() const;

    int target_ = -1;              // slot the open popup acts on
    bool creating_ = false;
    char name_[32] = {};

    enum class Page { Choose, Local, Online };
    Page page_ = Page::Choose;     // of the Multiplayer popup
    LocalPlan local_;
    std::vector<SDL_GameController*> probes_;   // opened to show which pad is being pressed
    bool list_open_ = false;       // a drop-down was open in the dialog last frame
    bool focus_first_ = false;     // see focus_first()
    bool focus_main_ = true;       // own window: Multiplayer takes the first focus
};

bool SlotScreenImpl::cancel_pressed() const {
    return !list_open_ && (ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
                           ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false));
}

// Call inside a dialog, after its widgets.
void SlotScreenImpl::note_open_list() {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    list_open_ = g.OpenPopupStack.Size > g.BeginPopupStack.Size;
}

void SlotScreenImpl::reload() {
    slots_ = {};
    recovered_ = 0;
    folder_problem_.clear();
    save::can_write_beside(paths_.save_path, &folder_problem_);
    for (int b = 0; b < 2; ++b) {
        books_[b] = {};
        const std::filesystem::path path =
            b ? save::extra_path(paths_.save_path) : paths_.save_path;
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) continue;
        std::string error;
        books_[b].image = Image::load(path, &error);
        if (!books_[b].image) {
            books_[b].broken = true;
            error_ = error;
        }
    }
    for (int file = 0; file < save::kFileCount; ++file) {
        const save::Place at = save::place(paths_.save_path, file);
        if (const auto& image = books_[at.extra].image) {
            slots_[file] = image->slots()[at.slot];
            if (image->recovered_files() & (1u << at.slot)) recovered_ |= 1u << file;
        }
    }
}

void SlotScreenImpl::folder_notice() const {
    if (folder_problem_.empty()) return;
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(error_colour(), "%s%s",
                       tr("Progress cannot be saved: ", "No se puede guardar el progreso: "),
                       folder_problem_.c_str());
    ImGui::PopTextWrapPos();
}

// Files the game would have dropped, until the repair reaches the disk.
void SlotScreenImpl::recovery_notice() const {
    std::string numbers;
    for (int file = 0; file < save::kFileCount; ++file) {
        if (!(recovered_ & (1u << file))) continue;
        numbers += (numbers.empty() ? "" : ", ") + std::to_string(file + 1);
    }
    if (numbers.empty()) return;
    ImGui::PushStyleColor(ImGuiCol_Text, warn_colour());
    ImGui::TextWrapped(
        tr("Data recovered (file %s): the game would have lost it. The next change saves "
           "it and keeps a copy of the old save.",
           "Datos recuperados (archivo %s): el juego los habría perdido. El próximo cambio "
           "los guarda y conserva una copia del guardado anterior."),
        numbers.c_str());
    ImGui::PopStyleColor();
}

std::string SlotScreenImpl::where_files_are() const {
    return tr("Files 1-3: ", "Archivos 1-3: ") + paths_.save_path.filename().string() +
           tr(". File 4: ", ". Archivo 4: ") +
           save::extra_path(paths_.save_path).filename().string();
}

bool SlotScreenImpl::store(Image& image, const std::filesystem::path& path) {
    std::error_code ec;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
    std::string error;
    if (!image.store(path, &error)) {
        error_ = error;
        return false;
    }
    error_.clear();
    reload();
    return true;
}

bool SlotScreenImpl::edit(bool (Image::*op)(int, std::string_view, std::string*), int slot,
                  const std::string& name) {
    const save::Place at = save::place(paths_.save_path, slot);
    // A .sav that cannot be read is never replaced by a new one.
    if (books_[at.extra].broken) return false;
    std::optional<Image> working = books_[at.extra].image;
    if (!working) {
        // First file on a new save: start from what the game writes on its
        // first boot, built from the player's ROM.
        std::ifstream in(paths_.rom_path, std::ios::binary);
        std::vector<std::uint8_t> rom((std::istreambuf_iterator<char>(in)),
                                      std::istreambuf_iterator<char>());
        working = Image::blank(rom, &error_);
        if (!working) return false;
    }
    if (!((*working).*op)(at.slot, name, &error_)) return false;
    return store(*working, at.path);
}

bool SlotScreenImpl::erase(int slot) {
    const save::Place at = save::place(paths_.save_path, slot);
    if (!books_[at.extra].image) return false;
    Image working = *books_[at.extra].image;
    if (!working.erase(at.slot, &error_)) return false;
    if (!store(working, at.path)) return false;
    // Its player becomes a guest, also if another file is made in its place.
    for (int& file : local_.file) {
        if (file == slot) file = kGuestFile;
    }
    return true;
}

void SlotScreenImpl::name_popup() {
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(tr("Name###Name", "Nombre###Name"), nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
        return;
    }
    ImGui::Text(creating_ ? tr("Name for file %d", "Nombre del archivo %d")
                          : tr("New name for file %d", "Nuevo nombre del archivo %d"),
                target_ + 1);
    ImGui::TextDisabled(tr("Up to %zu characters from the game's name grid.",
                           "Hasta %zu caracteres de la cuadrícula de nombres del juego."),
                        save::kNameMax);

    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(260.0f);
    bool submit = ImGui::InputText("##name", name_, sizeof(name_),
                                   ImGuiInputTextFlags_CallbackCharFilter |
                                       ImGuiInputTextFlags_EnterReturnsTrue,
                                   &grid_filter);
    truncate_codepoints(name_, save::kNameMax);

    // The grid, for the accented letters a keyboard may not have.
    const auto& grid = save::name_characters();
    const float cell = ImGui::GetFrameHeight();
    int column = 0;
    for (std::size_t i = 0; i < grid.size(); ++i) {
        if (grid[i] == " ") continue;  // the Space button below
        if (column++ % 16 != 0) ImGui::SameLine(0.0f, 4.0f);
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::Button(grid[i].c_str(), ImVec2(cell, cell)) &&
            codepoints(name_) < save::kNameMax) {
            std::strncat(name_, grid[i].c_str(), sizeof(name_) - std::strlen(name_) - 1);
        }
        ImGui::PopID();
    }
    if (ImGui::Button(tr("Space", "Espacio")) && codepoints(name_) < save::kNameMax) {
        std::strncat(name_, " ", sizeof(name_) - std::strlen(name_) - 1);
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Delete", "Suprimir"))) pop_last_codepoint(name_);

    ImGui::Separator();
    const bool valid = save::valid_name(name_);
    ImGui::BeginDisabled(!valid);
    submit = (ImGui::Button(tr("OK", "Aceptar"), ImVec2(120.0f, 0.0f)) || submit) && valid;
    ImGui::EndDisabled();
    ImGui::SameLine();
    const bool cancel = ImGui::Button(tr("Cancel", "Cancelar"), ImVec2(120.0f, 0.0f)) ||
                        cancel_pressed();
    if (submit) {
        if (edit(creating_ ? &Image::create : &Image::rename, target_, name_)) {
            ImGui::CloseCurrentPopup();
        }
    } else if (cancel) {
        ImGui::CloseCurrentPopup();
    }
    if (!error_.empty()) ImGui::TextColored(error_colour(), "%s", error_.c_str());
    note_open_list();
    ImGui::EndPopup();
}

void SlotScreenImpl::erase_popup() {
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(tr("Erase###Erase", "Borrar###Erase"), nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
        return;
    }
    ImGui::Text(tr("Erase file %d, \"%s\"?", "¿Borrar el archivo %d, «%s»?"), target_ + 1,
                slots_[target_].name.c_str());
    ImGui::TextDisabled(
        "%s", target_ < save::kSlotCount
                  ? tr("The cartridge shares its files with A Link to the Past:\n"
                       "that game's progress in this file is erased too.",
                       "El cartucho comparte sus archivos con A Link to the Past:\n"
                       "el progreso de ese juego en este archivo también se borra.")
                  : tr("This file is kept apart from the cartridge's save:\n"
                       "files 1-3 are not touched.",
                       "Este archivo se guarda aparte del guardado del cartucho:\n"
                       "los archivos 1-3 no se tocan."));
    ImGui::Separator();
    if (ImGui::Button(tr("Erase", "Borrar"), ImVec2(120.0f, 0.0f))) {
        if (erase(target_)) ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Cancel", "Cancelar"), ImVec2(120.0f, 0.0f)) || cancel_pressed()) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::SetItemDefaultFocus();   // confirming twice must not erase a file
    if (!error_.empty()) ImGui::TextColored(error_colour(), "%s", error_.c_str());
    note_open_list();
    ImGui::EndPopup();
}

// So players can see which entry of the list is the pad in their hands.
bool SlotScreenImpl::pad_pressed(const LocalPad& pad, int only) {
    SDL_GameController* controller = SDL_GameControllerFromInstanceID(pad.instance);
    if (!controller) {
        for (int device = 0; device < SDL_NumJoysticks() && !controller; ++device) {
            if (SDL_JoystickGetDeviceInstanceID(device) == pad.instance) {
                controller = SDL_GameControllerOpen(device);
                if (controller) probes_.push_back(controller);
            }
        }
    }
    if (!controller) return false;
    for (int button = 0; button < SDL_CONTROLLER_BUTTON_MAX; ++button) {
        if (only >= 0 && button != only) continue;
        if (SDL_GameControllerGetButton(controller, static_cast<SDL_GameControllerButton>(button))) return true;
    }
    return false;
}

// Player N gets the N-th file in use; the others play as guests. Controllers,
// keyboard and scale keep what the player last chose.
void SlotScreenImpl::default_local_plan() {
    local_.save_path = paths_.save_path;
    local_.file.fill(kGuestFile);
    int player = 0;
    for (int i = 0; i < save::kFileCount && player < kLocalMaxPlayers; ++i) {
        if (slots_[i].used) local_.file[player++] = i;
    }
}

int SlotScreenImpl::multiplayer_popup() {
    int result = kStay;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(tr("Multiplayer###Multiplayer", "Multijugador###Multiplayer"), nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
        return result;
    }
    const ImVec2 wide(240.0f, 0.0f);
    // Not on its first frame: the press that brought it back is still down.
    bool close = cancel_pressed() && !ImGui::IsWindowAppearing();

    if (page_ == Page::Choose) {
        if (ImGui::Button("Local", wide)) {
            default_local_plan();
            page_ = Page::Local;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%s", tr("2 to 4 players on this computer, split screen",
                                     "De 2 a 4 jugadores en este equipo, pantalla dividida"));
        ImGui::BeginDisabled(!kOnlineOffered);
        if (ImGui::Button(tr("Online", "En línea"), wide)) page_ = Page::Online;
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::TextDisabled("%s", kOnlineOffered
                                      ? tr("2 to 4 players over the internet or a LAN",
                                           "De 2 a 4 jugadores por internet o red local")
                                      : tr("Coming Soon", "Muy pronto"));
        ImGui::Separator();
        close = ImGui::Button(tr("Cancel", "Cancelar"), ImVec2(120.0f, 0.0f)) || close;
    } else if (page_ == Page::Local) {
        ImGui::TextUnformatted(tr("Players", "Jugadores"));
        for (int n = 2; n <= kLocalMaxPlayers; ++n) {
            ImGui::SameLine();
            ImGui::RadioButton(std::to_string(n).c_str(), &local_.players, n);
        }
        const std::vector<LocalPad> pads = local_pads();
        for (int p = 0; p < local_.players; ++p) {
            ImGui::PushID(p);
            ImGui::AlignTextToFramePadding();
            ImGui::Text(tr("Player %d", "Jugador %d"), p + 1);
            ImGui::SameLine(110.0f);
            auto label = [this](int file) {
                return file == kGuestFile
                           ? std::string(tr("Guest (not saved)", "Invitado (no se guarda)"))
                           : tr("File ", "Archivo ") + std::to_string(file + 1) + "  " + slots_[file].name;
            };
            ImGui::SetNextItemWidth(260.0f);
            if (ImGui::BeginCombo("##file", label(local_.file[p]).c_str())) {
                for (int file = kGuestFile; file < save::kFileCount; ++file) {
                    if (file != kGuestFile && !slots_[file].used) continue;
                    bool taken = false;
                    for (int q = 0; q < local_.players; ++q) {
                        taken |= q != p && file != kGuestFile && local_.file[q] == file;
                    }
                    ImGui::BeginDisabled(taken);
                    if (ImGui::Selectable(label(file).c_str(), local_.file[p] == file)) local_.file[p] = file;
                    ImGui::EndDisabled();
                }
                ImGui::EndCombo();
            }
            // The controller is chosen by name, never by SDL's device order.
            auto pad_label = [&pads](int index) {
                if (index == kNoPad) return std::string(tr("No controller", "Sin mando"));
                std::string text = tr("Controller ", "Mando ") + std::to_string(index + 1);
                return index < static_cast<int>(pads.size())
                           ? text + "  " + pads[index].name
                           : text + tr("  (not connected)", "  (no conectado)");
            };
            ImGui::SameLine();
            ImGui::SetNextItemWidth(300.0f);
            if (ImGui::BeginCombo("##pad", pad_label(local_.pad[p]).c_str())) {
                for (int index = kNoPad; index < static_cast<int>(pads.size()); ++index) {
                    if (!ImGui::Selectable(pad_label(index).c_str(), local_.pad[p] == index)) continue;
                    // Taking another player's controller swaps the two.
                    for (int q = 0; q < kLocalMaxPlayers; ++q) {
                        if (q != p && index != kNoPad && local_.pad[q] == index) local_.pad[q] = local_.pad[p];
                    }
                    local_.pad[p] = index;
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            bool keyboard = local_.keyboard == p;
            if (ImGui::Checkbox(tr("Keyboard", "Teclado"), &keyboard)) {
                local_.keyboard = keyboard ? p : -1;
            }
            if (local_.pad[p] >= 0 && local_.pad[p] < static_cast<int>(pads.size()) &&
                pad_pressed(pads[local_.pad[p]])) {
                ImGui::SameLine();
                ImGui::TextColored(good_colour(), "%s", tr("pressed", "pulsado"));
            }
            ImGui::PopID();
        }
        if (local_.keyboard >= local_.players) local_.keyboard = -1;
        int unable = 0;
        for (int p = 0; p < local_.players; ++p) {
            unable += local_.keyboard != p &&
                      (local_.pad[p] < 0 || local_.pad[p] >= static_cast<int>(pads.size()));
        }
        ImGui::TextDisabled("%s", tr("Hold a button on a controller to see whose it is.",
                                     "Mantén pulsado un botón de un mando para saber de quién es."));
        if (unable) {
            ImGui::TextColored(warn_colour(),
                               tr("%d player(s) have no connected controller or keyboard and cannot move.",
                                  "%d jugador(es) sin mando conectado ni teclado: no podrán moverse."),
                               unable);
        }
        ImGui::Separator();
        // Tighter lines from here to the buttons: with four players in 16:9
        // the whole page still has to fit the screen's smallest window.
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                            ImVec2(ImGui::GetStyle().ItemSpacing.x, 4.0f));
        // Both settings are two-way, so the second entry is the bool itself.
        const char* const image_sizes[] = {
            tr("Fit to available space", "Ajustar al espacio disponible"),
            tr("Whole-number scale (advanced)", "Escala entera (avanzado)")};
        const float column = ui::language() == ui::Language::Spanish ? 200.0f : 140.0f;
        choice_row(tr("Image size", "Tamaño de imagen"), column, image_sizes, local_.integer_scale);
        ImGui::TextDisabled("%s", local_.integer_scale
                                      ? tr("Every pixel the same size; leaves larger borders.",
                                           "Todos los píxeles iguales; deja bordes mayores.")
                                      : tr("As large as possible, without stretching or cropping.",
                                           "Lo más grande posible, sin deformar ni recortar."));
        const char* const aspect_ratios[] = {"3:2 (original)",
                                             tr("16:9 (experimental)", "16:9 (experimental)")};
        choice_row(tr("Aspect ratio", "Proporción"), column, aspect_ratios, local_.wide);
        if (local_.wide) {
            ImGui::TextDisabled("%s", tr(
                "Shows more of the stage. Some screens stay 3:2 with bands; an object may appear late on the left.",
                "Muestra más escenario. Algunas pantallas siguen en 3:2 con bandas;\n"
                "un objeto puede aparecer tarde por la izquierda."));
        }
        // Measured 19 Nov 2026 (docs/DESIGN.md section 11): four GBAs in 16:9
        // need about as much time per frame as the GBA gives.
        if (local_.wide && local_.players == 4) {
            ImGui::TextColored(warn_colour(), "%s", tr(
                "With 4 players 16:9 may run below full speed; use 3:2 if the game slows down.",
                "Con 4 jugadores, 16:9 puede no llegar a la velocidad completa; usa 3:2 si va lento."));
        }
        ImGui::TextDisabled("%s", tr("Each file is saved back on its own; a guest's progress is not kept.",
                                     "Cada archivo se guarda por separado; lo de un invitado no se conserva."));
        ImGui::PopStyleVar();
        ImGui::Separator();
        // A .sav that cannot be read leaves every player a guest, and the
        // session would end with an error; the files page says why.
        if (broken()) {
            ImGui::TextColored(error_colour(), "%s", tr(
                "The save file cannot be read, so local play cannot start.",
                "El guardado no se puede leer: el juego local no puede empezar."));
        }
        // Every file is played by one GBA at most (its blocks are merged back).
        ImGui::BeginDisabled(broken() || !valid_local_plan(local_, slots_));
        if (ImGui::Button(tr("Start", "Empezar"), ImVec2(120.0f, 0.0f))) result = kSlotScreenLocal;
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(tr("Back", "Volver"), ImVec2(120.0f, 0.0f))) page_ = Page::Choose;
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tr("Color and fullscreen are set in the launcher's Settings.",
                                  "Color y pantalla completa: en Ajustes del launcher."));
    } else {
        ImGui::TextUnformatted(tr("Online rooms are on the launcher's netplay page.",
                                  "Las salas en línea están en la página netplay del launcher."));
        ImGui::TextDisabled("%s", tr("Every player needs their own copy of the game.",
                                     "Cada jugador necesita su propia copia del juego."));
        ImGui::Separator();
        if (ImGui::Button(tr("Open the launcher", "Abrir el launcher"), ImVec2(200.0f, 0.0f))) {
            result = kSlotScreenOnline;
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Back", "Volver"), ImVec2(120.0f, 0.0f))) page_ = Page::Choose;
    }
    if (close || result != kStay) ImGui::CloseCurrentPopup();
    note_open_list();
    ImGui::EndPopup();
    return result;
}

const char* SlotScreenImpl::slot_rows(int& result, bool can_play) {
    const char* open_popup = nullptr;
    const bool spanish = ui::language() == ui::Language::Spanish;
    const float button_w = spanish ? 130.0f : 110.0f;
    const float name_x = spanish ? 140.0f : 90.0f;
    const ImGuiStyle& style = ImGui::GetStyle();
    ImVec2 inset = style.WindowPadding;
    // All the files and the lines under them fit the launcher's smallest window:
    // the rows give up height where there is none to spare.
    const float under = recovered_ ? 4.0f : 2.0f;   // text lines below the rows
    const float room =
        ImGui::GetContentRegionAvail().y - ImGui::GetTextLineHeightWithSpacing() * under;
    const float fit = std::floor(
        (room / save::kFileCount - ImGui::GetFrameHeight() - style.ItemSpacing.y) * 0.5f);
    inset.y = std::clamp(fit, 8.0f, inset.y);
    const float row_h = ImGui::GetFrameHeight() + inset.y * 2.0f;
    for (int i = 0; i < save::kFileCount; ++i) {
        const bool unreadable = books_[i >= save::kSlotCount].broken;
        // One player's game exists for the cartridge's own files only.
        const bool playable = can_play && i < save::kSlotCount;
        ImGui::PushID(i);
        // A drawn card rather than a child window, so that arrows and the
        // D-pad reach the rows from outside (see fs_sala.cpp, body()).
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        const ImVec2 end(at.x + width, at.y + row_h);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        // The launcher's body clears ChildBg; its popup colour is the panel.
        const ImGuiCol fill = style.Colors[ImGuiCol_ChildBg].w > 0.0f ? ImGuiCol_ChildBg
                                                                     : ImGuiCol_PopupBg;
        draw->AddRectFilled(at, end, ImGui::GetColorU32(fill), style.ChildRounding);
        draw->AddRect(at, end, ImGui::GetColorU32(ImGuiCol_Border), style.ChildRounding);
        const float row_y = at.y + inset.y;
        ImGui::SetCursorScreenPos(ImVec2(at.x + inset.x, row_y));
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled(tr("FILE %d", "ARCHIVO %d"), i + 1);
        ImGui::SameLine();
        ImGui::SetCursorScreenPos(ImVec2(at.x + inset.x + name_x, row_y));
        ImGui::AlignTextToFramePadding();
        if (slots_[i].used) {
            ImGui::TextUnformatted(slots_[i].name.c_str());
        } else {
            ImGui::TextDisabled("%s", unreadable ? "-" : tr("Empty", "Vacío"));
        }

        const int buttons = slots_[i].used ? (playable ? 3 : 2) : 1;
        ImGui::SameLine();
        ImGui::SetCursorScreenPos(ImVec2(
            end.x - inset.x - buttons * button_w - (buttons - 1) * style.ItemSpacing.x, row_y));
        ImGui::BeginDisabled(unreadable);
        if (i == 0 && focus_first_) {
            ImGui::SetKeyboardFocusHere();
            ImGui::SetNavCursorVisible(true);
            focus_first_ = false;
        }
        if (slots_[i].used) {
            if (playable) {
                if (ImGui::Button(tr("Play", "Jugar"), ImVec2(button_w, 0.0f))) result = i;
                ImGui::SameLine();
            }
            if (ImGui::Button(tr("Rename", "Renombrar"), ImVec2(button_w, 0.0f))) {
                std::snprintf(name_, sizeof(name_), "%s", slots_[i].name.c_str());
                creating_ = false;
                target_ = i;
                open_popup = "###Name";
            }
            ImGui::SameLine();
            if (ImGui::Button(tr("Erase", "Borrar"), ImVec2(button_w, 0.0f))) {
                target_ = i;
                open_popup = "###Erase";
            }
        } else if (ImGui::Button(tr("New file", "Nuevo"), ImVec2(button_w, 0.0f))) {
            name_[0] = '\0';
            creating_ = true;
            target_ = i;
            open_popup = "###Name";
        }
        ImGui::EndDisabled();
        ImGui::SetCursorScreenPos(at);
        ImGui::Dummy(ImVec2(width, row_h));
        ImGui::PopID();
    }
    return open_popup;
}

void SlotScreenImpl::dialogs(const char* open_popup) {
    if (open_popup) {
        error_.clear();
        list_open_ = false;
        ImGui::OpenPopup(open_popup);
    }
    name_popup();
    erase_popup();
}

int SlotScreenImpl::draw(const ImFont* title_font) {
    int result = kStay;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("##files", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

    ImGui::PushFont(const_cast<ImFont*>(title_font));
    ImGui::TextUnformatted("Four Swords");
    ImGui::PopFont();
    ImGui::TextDisabled("%s", kSinglePlayerOffered
                                  ? tr("Choose a file", "Elige un archivo")
                                  : tr("Save files. Single player: Coming Soon",
                                       "Partidas guardadas. Un jugador: muy pronto"));
    ImGui::Spacing();

    const char* open_popup = slot_rows(result, kSinglePlayerOffered);
    const float button_w = 110.0f;

    ImGui::Spacing();
    if (ImGui::Button(tr("Back", "Volver"), ImVec2(button_w, 0.0f)) ||
        (!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) &&
         ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {
        result = kSlotScreenBack;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(broken());
    // Without single player, local play is the main action here too.
    if (!kSinglePlayerOffered && focus_main_ && !broken()) {
        ImGui::SetKeyboardFocusHere();
        ImGui::SetNavCursorVisible(true);
        focus_main_ = false;
    }
    if (ImGui::Button(tr("Multiplayer", "Multijugador"), ImVec2(button_w * 1.4f, 0.0f))) {
        page_ = Page::Choose;
        list_open_ = false;
        open_popup = "###Multiplayer";
    }
    ImGui::EndDisabled();
    ImGui::TextDisabled("%s", where_files_are().c_str());
    folder_notice();
    recovery_notice();
    if (!error_.empty() && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
        ImGui::TextColored(error_colour(), "%s", error_.c_str());
    }

    dialogs(open_popup);
    if (const int chosen = multiplayer_popup(); chosen != kStay) result = chosen;
    ImGui::End();
    return result;
}

int SlotScreenImpl::draw_embedded(bool can_play) {
    int result = kStay;
    const char* open_popup = slot_rows(result, can_play);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("%s", where_files_are().c_str());
    ImGui::PopTextWrapPos();
    folder_notice();
    recovery_notice();
    if (!error_.empty() && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
        ImGui::TextColored(error_colour(), "%s", error_.c_str());
    }
    dialogs(open_popup);
    return result;
}

void SlotScreenImpl::open_local() {
    reload();
    default_local_plan();
}

void SlotScreenImpl::reopen_local() {
    reload();
    local_.save_path = paths_.save_path;
    // A file that is no longer there (the .sav changed or cannot be read).
    for (int& file : local_.file) {
        if (file != kGuestFile && !slots_[file].used) file = kGuestFile;
    }
}

SlotPanel::SlotPanel(const SlotScreen& screen) : impl_(std::make_unique<SlotScreenImpl>(screen)) {}
SlotPanel::~SlotPanel() = default;
const std::filesystem::path& SlotPanel::save_path() const { return impl_->save_path(); }
void SlotPanel::reload() {
    impl_->reload();
    impl_->focus_first();
}
int SlotPanel::draw_files(bool can_play) { return impl_->draw_embedded(can_play); }
void SlotPanel::open_local() { impl_->open_local(); }
void SlotPanel::reopen_local() { impl_->reopen_local(); }
bool SlotPanel::pad_held(const LocalPad& pad, int button) {
    return impl_->pad_pressed(pad, button);
}
LocalPlan& SlotPanel::local() { return impl_->local(); }
const std::array<save::Slot, save::kFileCount>& SlotPanel::slots() const { return impl_->slots(); }
bool SlotPanel::broken() const { return impl_->broken(); }
const std::string& SlotPanel::folder_problem() const { return impl_->folder_problem(); }

int run_slot_screen(SlotScreen& paths) {
    if (SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "[fsr] file screen: %s\n", SDL_GetError());
        return kSlotScreenQuit;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window* window = SDL_CreateWindow(
        "FourSwordsRecomp \xE2\x80\x94 Files", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        880, 640, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_GLContext gl = window ? SDL_GL_CreateContext(window) : nullptr;
    if (!gl) {
        // The same cause as an OpenGL backend that will not start below: no
        // OpenGL 3.3 from this machine. Say so instead of closing in silence.
        const std::string reason = SDL_GetError();
        std::fprintf(stderr, "[fsr] file screen: %s\n", reason.c_str());
        if (window) SDL_DestroyWindow(window);
        SDL_GL_ResetAttributes();
        report_gl_failure("file screen", reason.c_str());
        SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER);
        return kSlotScreenNoGl;
    }
    SDL_SetWindowMinimumSize(window, 800, 600);  // the name dialog fits
    SDL_GL_MakeCurrent(window, gl);
    SDL_GL_SetSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    const LauncherTheme theme = launcher_theme_gba();
    apply_theme(theme);

    // Latin-1 plus the Œ œ ligatures and the em dash: every grid character.
    static const ImWchar kRanges[] = {0x0020, 0x00FF, 0x0152, 0x0153, 0x2014, 0x2014, 0};
    const std::string font = sdl_base_path() + "assets/fonts/LatoLatin-Regular.ttf";
    const std::string bold = sdl_base_path() + "assets/fonts/LatoLatin-Bold.ttf";
    ImFont* title_font = nullptr;
    if (std::ifstream(font).good() && std::ifstream(bold).good()) {
        io.Fonts->AddFontFromFileTTF(font.c_str(), 20.0f, nullptr, kRanges);
        title_font = io.Fonts->AddFontFromFileTTF(bold.c_str(), 34.0f, nullptr, kRanges);
    } else {
        // Without the launcher's fonts the accented letters show as '?'.
        std::fprintf(stderr, "[fsr] file screen: %s missing\n", font.c_str());
        io.Fonts->AddFontDefault();
        title_font = io.Fonts->Fonts[0];
    }

    ImGui_ImplSDL2_InitForOpenGL(window, gl);
    if (!ImGui_ImplOpenGL3_Init("#version 330")) {
        // The loader could not get OpenGL 3 from the context (software GDI
        // renderer, no driver): any GL call below would crash. The OpenGL
        // backend left no data, so there is no OpenGL3_Shutdown to call.
        typedef const unsigned char* (*GetStringFn)(unsigned int);
        auto get = reinterpret_cast<GetStringFn>(SDL_GL_GetProcAddress("glGetString"));
        std::string detail;
        if (get) {
            const char* renderer = reinterpret_cast<const char*>(get(GL_RENDERER));
            const char* version = reinterpret_cast<const char*>(get(GL_VERSION));
            detail = std::string(renderer ? renderer : "?") + ", OpenGL " + (version ? version : "?");
        }
        ImGui_ImplSDL2_Shutdown();
        ImGui::DestroyContext();
        SDL_GL_DeleteContext(gl);
        SDL_DestroyWindow(window);
        SDL_GL_ResetAttributes();
        report_gl_failure("file screen", detail.c_str());
        SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER);
        return kSlotScreenNoGl;
    }

    SlotScreenImpl screen(paths);
    int result = kStay;
    while (result == kStay) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            ImGui_ImplSDL2_ProcessEvent(&ev);
            if (ev.type == SDL_QUIT ||
                (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_CLOSE &&
                 ev.window.windowID == SDL_GetWindowID(window))) {
                result = kSlotScreenQuit;
            }
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        const int picked = screen.draw(title_font);
        if (result == kStay) result = picked;
        ImGui::Render();
        glViewport(0, 0, static_cast<int>(io.DisplaySize.x * io.DisplayFramebufferScale.x),
                   static_cast<int>(io.DisplaySize.y * io.DisplayFramebufferScale.y));
        glClearColor(theme.background.r, theme.background.g, theme.background.b, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
    }
    if (result == kSlotScreenLocal) paths.local = screen.local();

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DeleteContext(gl);
    SDL_DestroyWindow(window);
    SDL_GL_ResetAttributes();
    SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER);
    return result;
}

}  // namespace fsr
