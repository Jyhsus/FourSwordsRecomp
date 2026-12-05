#include "fs_ui_prefs.h"

#include <fstream>
#include <system_error>

namespace fsr::ui {
namespace {

Language g_language = Language::English;

std::string trim(const std::string& s) {
    const std::size_t first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}

}  // namespace

void load(const std::filesystem::path& file, Prefs& prefs) {
    std::ifstream in(file);
    if (!in) return;
    std::string line;
    while (std::getline(in, line)) {
        line = line.substr(0, line.find_first_of("#;"));
        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) continue;
        const std::string key = trim(line.substr(0, equals));
        const std::string value = trim(line.substr(equals + 1));
        if (key == "theme") {
            if (value == "dark" || value == "light") {
                prefs.theme = value == "light" ? Theme::Light : Theme::Dark;
            }
        } else if (key == "language") {
            if (value == "en" || value == "es") {
                prefs.language = value == "es" ? Language::Spanish : Language::English;
            }
        }
    }
}

bool save(const std::filesystem::path& file, const Prefs& prefs, std::string* error) {
    std::filesystem::path temporary = file;
    temporary += ".tmp";
    std::error_code ec;
    {
        std::ofstream out(temporary, std::ios::trunc);
        out << "# FourSwordsRecomp: the launcher's theme and language.\n"
               "# Delete this file to go back to the defaults.\n"
               "version = 1\n"
            << "theme = " << (prefs.theme == Theme::Light ? "light" : "dark") << '\n'
            << "language = " << (prefs.language == Language::Spanish ? "es" : "en") << '\n';
        out.close();
        if (!out) {
            if (error) *error = "cannot write " + temporary.string();
            std::filesystem::remove(temporary, ec);
            return false;
        }
    }
    std::filesystem::rename(temporary, file, ec);
    if (ec) {
        if (error) *error = "cannot replace " + file.string() + ": " + ec.message();
        std::filesystem::remove(temporary, ec);
        return false;
    }
    return true;
}

void set_language(Language language) { g_language = language; }

Language language() { return g_language; }

const char* tr(const char* english, const char* spanish) {
    return g_language == Language::Spanish ? spanish : english;
}

}  // namespace fsr::ui
