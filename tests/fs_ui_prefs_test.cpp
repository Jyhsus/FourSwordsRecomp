// fs_ui_prefs_test.cpp — the launcher's theme and language file
// (src/fs_ui_prefs.h, docs/DESIGN.md section 12). No ROM, no SDL. Works in a
// folder of its own under the system's temporary directory.
//
//   ctest --test-dir build -R fs_ui_prefs

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "fs_ui_prefs.h"

namespace {

namespace fs = std::filesystem;
using fsr::ui::Language;
using fsr::ui::Prefs;
using fsr::ui::Theme;

int failures = 0;

void check(bool ok, const char* what, int line) {
    if (ok) return;
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++failures;
}
#define CHECK(x) check((x), #x, __LINE__)

Prefs loaded(const fs::path& file, const std::string& text) {
    {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << text;
    }
    Prefs prefs;
    fsr::ui::load(file, prefs);
    return prefs;
}

}  // namespace

int main() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path dir = fs::temp_directory_path() / ("fs_ui_prefs_test_" + std::to_string(stamp));
    fs::create_directories(dir);
    const fs::path file = dir / "ui.ini";

    // No file: dark and English.
    Prefs prefs;
    fsr::ui::load(file, prefs);
    CHECK(prefs.theme == Theme::Dark && prefs.language == Language::English);

    // Every combination survives a save and a load.
    for (const Theme theme : {Theme::Dark, Theme::Light}) {
        for (const Language language : {Language::English, Language::Spanish}) {
            CHECK(fsr::ui::save(file, {theme, language}));
            Prefs again{theme == Theme::Dark ? Theme::Light : Theme::Dark,
                        language == Language::English ? Language::Spanish : Language::English};
            fsr::ui::load(file, again);
            CHECK(again.theme == theme && again.language == language);
        }
    }
    CHECK(!fs::exists(dir / "ui.ini.tmp"));

    // Bad values and unknown keys leave the defaults; a good key still counts.
    const Prefs bad = loaded(file, "theme = blue\nlanguage = fr\nfuture = 1\n");
    CHECK(bad.theme == Theme::Dark && bad.language == Language::English);
    const Prefs mixed = loaded(file, "[ui]\r\n; note\r\ntheme=light # yes\r\nlanguage =\r\n");
    CHECK(mixed.theme == Theme::Light && mixed.language == Language::English);

    std::string error;
    CHECK(!fsr::ui::save(dir / "no_such_folder" / "x.ini", {}, &error));
    CHECK(!error.empty());

    CHECK(std::strcmp(fsr::ui::tr("Play", "Jugar"), "Play") == 0);
    fsr::ui::set_language(Language::Spanish);
    CHECK(std::strcmp(fsr::ui::tr("Play", "Jugar"), "Jugar") == 0);

    std::error_code ec;
    fs::remove_all(dir, ec);
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("fs_ui_prefs: ok\n");
    return 0;
}
