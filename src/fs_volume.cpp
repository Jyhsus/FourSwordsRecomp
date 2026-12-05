#include "fs_volume.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>
#include <vector>

namespace fsr::volume {
namespace {

std::string trim(const std::string& s) {
    const std::size_t b = s.find_first_not_of(" \t\r");
    if (b == std::string::npos) return {};
    const std::size_t e = s.find_last_not_of(" \t\r");
    return s.substr(b, e - b + 1);
}

std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    std::size_t from = 0;
    for (;;) {
        const std::size_t at = text.find('\n', from);
        if (at == std::string::npos) {
            lines.push_back(text.substr(from));
            return lines;
        }
        lines.push_back(text.substr(from, at - from));
        from = at + 1;
    }
}

std::string join_lines(const std::vector<std::string>& lines) {
    std::string out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i) out += '\n';
        out += lines[i];
    }
    return out;
}

bool is_header(const std::string& line) {
    const std::string t = trim(line);
    return !t.empty() && t[0] == '[';
}

// [Launcher], as the engine's own reader takes it (a prefix match).
bool launcher_header(const std::string& line) {
    return trim(line).rfind("[Launcher]", 0) == 0;
}

// The number of a `volume = N` line of the section, or nothing.
bool volume_line(const std::string& line, std::optional<int>* value) {
    const std::string t = trim(line);
    if (t.empty() || t[0] == '#' || t[0] == ';' || t[0] == '[') return false;
    const std::size_t eq = t.find('=');
    if (eq == std::string::npos || trim(t.substr(0, eq)) != "volume") return false;
    const std::string v = trim(t.substr(eq + 1));
    char* end = nullptr;
    const long n = std::strtol(v.c_str(), &end, 10);
    if (value) {
        if (end == v.c_str()) value->reset();
        else value->emplace(static_cast<int>(std::clamp(n, 0L, 100L)));
    }
    return true;
}

std::string read_file(const std::filesystem::path& file, bool* exists) {
    std::ifstream in(file, std::ios::binary);
    *exists = static_cast<bool>(in);
    if (!in) return {};
    std::ostringstream all;
    all << in.rdbuf();
    return all.str();
}

}  // namespace

std::optional<int> read(const std::string& text) {
    std::optional<int> found;
    bool in_section = false;
    for (const std::string& line : split_lines(text)) {
        if (is_header(line)) {
            in_section = launcher_header(line);
            continue;
        }
        std::optional<int> value;
        if (in_section && volume_line(line, &value)) found = value;   // the last one counts
    }
    return found;
}

std::string with_volume(const std::string& text, int pct) {
    pct = std::clamp(pct, 0, 100);
    const std::string number = "volume = " + std::to_string(pct);
    const bool crlf = text.find("\r\n") != std::string::npos;
    std::vector<std::string> lines = split_lines(text);
    bool in_section = false, replaced = false;
    std::size_t header_at = lines.size();
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (is_header(lines[i])) {
            in_section = launcher_header(lines[i]);
            if (in_section && header_at == lines.size()) header_at = i;
            continue;
        }
        if (in_section && volume_line(lines[i], nullptr)) {
            const bool cr = !lines[i].empty() && lines[i].back() == '\r';
            lines[i] = number + (cr ? "\r" : "");
            replaced = true;
        }
    }
    if (replaced) return join_lines(lines);
    const std::string eol = crlf ? "\r" : "";
    if (header_at < lines.size()) {   // right under the section's header
        lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(header_at) + 1, number + eol);
        return join_lines(lines);
    }
    // No [Launcher] section: it goes at the end, on a line of its own.
    std::string out = text;
    if (!out.empty() && out.back() != '\n') out += crlf ? "\r\n" : "\n";
    out += "[Launcher]" + eol + "\n" + number + eol + "\n";
    return out;
}

std::optional<int> stored(const std::filesystem::path& folder) {
    bool exists = false;
    const std::string text = read_file(folder / kFileName, &exists);
    return exists ? read(text) : std::nullopt;
}

bool store(const std::filesystem::path& folder, int pct, std::string* error) {
    const std::filesystem::path file = folder / kFileName;
    bool exists = false;
    const std::string before = read_file(file, &exists);
    const std::string after = with_volume(before, pct);
    if (exists && after == before) return true;   // nothing to write
    std::filesystem::path temporary = file;
    temporary += ".tmp";
    std::error_code ec;
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out << after;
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

bool seed_default(const std::filesystem::path& folder, std::string* error) {
    if (stored(folder)) return false;
    return store(folder, kDefault, error);
}

}  // namespace fsr::volume
