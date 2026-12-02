#pragma once
// fs_ui_prefs.h — the launcher's own look: theme and language, kept next to the
// executable (docs/DESIGN.md section 12). SDL-free so
// tests/fs_ui_prefs_test.cpp can check it.
//
//   version = 1
//   theme = dark         dark or light
//   language = en        en or es
//
// Game settings stay where they were (config.ini, fsr_local_settings.ini).

#include <filesystem>
#include <string>

namespace fsr::ui {

constexpr const char* kFileName = "fsr_launcher_ui.ini";

enum class Theme { Dark, Light };
enum class Language { English, Spanish };

struct Prefs {
    Theme theme = Theme::Dark;
    Language language = Language::English;
};

// Reads the file into prefs. A missing or unreadable file, an absent key or a
// bad value leaves that field as it is.
void load(const std::filesystem::path& file, Prefs& prefs);

// Writes the file through a temporary one. False, with *error set, when it
// cannot be written; an older file then stays as it was.
bool save(const std::filesystem::path& file, const Prefs& prefs, std::string* error = nullptr);

// The language tr() answers in, for the launcher and the file screen.
void set_language(Language language);
Language language();

// Both texts are UTF-8 literals; returns the one in the current language.
const char* tr(const char* english, const char* spanish);

}  // namespace fsr::ui
