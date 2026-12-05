#pragma once
// fs_volume.h — the game volume the launcher and the pause menu share: the
// `volume` key of config.ini's [Launcher] section, 0-100 (docs/DESIGN.md section 12).
// SDL-free so tests/fs_volume_test.cpp can check it.
//
// A volume that is stored is always respected, 0 included. Only an installation
// with no stored volume starts at kDefault, which seed_default() writes once.
// Every other line of config.ini is kept as it is.

#include <filesystem>
#include <optional>
#include <string>

namespace fsr::volume {

constexpr int kDefault = 50;
constexpr const char* kFileName = "config.ini";

// The text's [Launcher] `volume`, clamped to 0-100; nothing when the key is
// absent or has no number.
std::optional<int> read(const std::string& text);

// The text with [Launcher] `volume = pct` (clamped): the key's line replaced,
// else added to the section, else the section added. Nothing else changes, line
// endings included.
std::string with_volume(const std::string& text, int pct);

// The folder's config.ini. Nothing when there is no file or no stored volume.
std::optional<int> stored(const std::filesystem::path& folder);

// Writes the volume through a temporary file. False, with *error set, when it
// cannot be written; an older file then stays as it was.
bool store(const std::filesystem::path& folder, int pct, std::string* error = nullptr);

// A new installation (no stored volume) gets kDefault; a stored one is left alone.
// True when the file was written.
bool seed_default(const std::filesystem::path& folder, std::string* error = nullptr);

}  // namespace fsr::volume
