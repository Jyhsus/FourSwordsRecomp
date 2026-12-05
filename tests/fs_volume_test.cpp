// Host-side check of the shared game volume (src/fs_volume.cpp): reading and
// writing config.ini's [Launcher] volume, the default of a new installation, and
// a stored volume (0% included) left alone. No ROM, no SDL.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "fs_volume.h"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

std::string slurp(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream all;
    all << in.rdbuf();
    return all.str();
}

void spit(const std::filesystem::path& file, const std::string& text) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << text;
}

void text_tests() {
    using namespace fsr::volume;
    check(!read(""), "an empty text has no volume");
    check(!read("[Launcher]\nscale = 3\n"), "a section without the key has none");
    check(read("[Launcher]\nvolume = 80\n") == 80, "reads 80");
    check(read("[Launcher]\nvolume = 0\n") == 0, "reads 0, which is a volume");
    check(read("[Launcher]\nvolume = 250\n") == 100, "clamps above 100");
    check(read("[Launcher]\nvolume = -5\n") == 0, "clamps below 0");
    check(read("[Launcher]\r\nvolume = 35\r\n") == 35, "reads a line ending in CRLF");
    check(!read("[Launcher]\nvolume = loud\n"), "a key with no number has no volume");
    check(!read("[Other]\nvolume = 70\n"), "another section's key is not the launcher's");
    check(!read("; volume = 70\n[Launcher]\n# volume = 60\n"), "comments are not keys");
    check(read("[Launcher]\nvolume = 10\nvolume = 20\n") == 20, "the last one counts, as the engine reads it");

    const std::string base = "[Launcher]\nscale = 3\nvolume = 100\nskip_launcher = 0\n\n[KeyMap]\nPause = P\n";
    check(with_volume(base, 40) == "[Launcher]\nscale = 3\nvolume = 40\nskip_launcher = 0\n\n[KeyMap]\nPause = P\n",
          "replaces the line and nothing else");
    check(with_volume(base, 400) == with_volume(base, 100), "clamps what it writes");
    check(with_volume(base, -9).find("volume = 0\n") != std::string::npos, "writes 0");

    check(with_volume("[Launcher]\nscale = 3\n", 50) == "[Launcher]\nvolume = 50\nscale = 3\n",
          "adds the key under the section header");
    check(with_volume("[KeyMap]\nPause = P\n", 50) == "[KeyMap]\nPause = P\n[Launcher]\nvolume = 50\n",
          "adds the section when there is none");
    check(with_volume("", 50) == "[Launcher]\nvolume = 50\n", "an empty text becomes the section");
    check(with_volume("[KeyMap]\nPause = P", 50) == "[KeyMap]\nPause = P\n[Launcher]\nvolume = 50\n",
          "a last line with no newline is kept and ended");
    check(with_volume("[Launcher]\r\nscale = 3\r\nvolume = 100\r\n", 20) ==
              "[Launcher]\r\nscale = 3\r\nvolume = 20\r\n",
          "keeps CRLF when it replaces");
    check(with_volume("[Launcher]\r\nscale = 3\r\n", 20) == "[Launcher]\r\nvolume = 20\r\nscale = 3\r\n",
          "keeps CRLF when it adds");
    check(read(with_volume(base, 65)) == 65, "what is written is read back");
    check(with_volume("[Other]\nvolume = 70\n[Launcher]\nscale = 1\n", 30) ==
              "[Other]\nvolume = 70\n[Launcher]\nvolume = 30\nscale = 1\n",
          "another section's volume is not touched");
}

void file_tests() {
    using namespace fsr::volume;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "fsr_volume_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);

    check(!stored(dir), "no file, no stored volume");
    std::string error;
    check(seed_default(dir, &error), "a new installation is seeded");
    check(stored(dir) == kDefault && kDefault == 50, "and starts at 50%");
    check(slurp(dir / kFileName) == "[Launcher]\nvolume = 50\n", "with only that line");
    check(!fs::exists(dir / "config.ini.tmp"), "no temporary file is left");
    check(!seed_default(dir, &error), "a second start writes nothing");

    // A launcher's file without the key: seeded, everything else kept.
    spit(dir / kFileName, "[Launcher]\nscale = 4\nfullscreen = 1\n\n[KeyMap]\nPause = P\n");
    check(seed_default(dir, &error), "a file without the key is seeded");
    check(slurp(dir / kFileName) ==
              "[Launcher]\nvolume = 50\nscale = 4\nfullscreen = 1\n\n[KeyMap]\nPause = P\n",
          "and keeps its other lines");

    // A stored volume is respected, 100 and 0 included.
    for (const int kept : {100, 0, 7}) {
        spit(dir / kFileName, "[Launcher]\nvolume = " + std::to_string(kept) + "\nscale = 2\n");
        const std::string before = slurp(dir / kFileName);
        check(!seed_default(dir, &error), "a stored volume is not seeded over");
        check(slurp(dir / kFileName) == before, "the file is byte for byte the same");
        check(stored(dir) == kept, "and the stored value stays");
    }

    // The pause menu's write.
    spit(dir / kFileName, "[Launcher]\nvolume = 100\nscale = 2\n");
    check(store(dir, 20, &error), "stores a new volume");
    check(stored(dir) == 20, "reads it back");
    check(slurp(dir / kFileName) == "[Launcher]\nvolume = 20\nscale = 2\n", "touching only that line");
    check(store(dir, 0, &error) && stored(dir) == 0, "stores 0");
    check(store(dir, 0, &error), "storing the same value is not an error");

    // A folder that cannot be written says why and leaves the old file.
    spit(dir / kFileName, "[Launcher]\nvolume = 60\n");
    fs::create_directory(dir / "config.ini.tmp");   // the temporary file's name is taken
    error.clear();
    check(!store(dir, 10, &error) && !error.empty(), "a failed write reports it");
    check(stored(dir) == 60, "and the stored volume stays");
    fs::remove_all(dir / "config.ini.tmp", ec);
    check(!store(dir / "nowhere", 10, &error) && !error.empty(), "a missing folder reports it");

    fs::remove_all(dir, ec);
}

}  // namespace

int main() {
    text_tests();
    file_tests();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("fs_volume: all checks passed\n");
    return 0;
}
