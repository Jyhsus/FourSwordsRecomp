// fs_save_test.cpp — checks src/fs_save.cpp against saves the game wrote.
//
// The expected checksums come from files created on the "ENTER A NAME"
// screen of the recompiled game (name "ZZ" -> 0xEAD7, "AAA" -> 0xD22F).
// Optional: FSR_TEST_ROM=<rom> FSR_TEST_FRESH_SAV=<sav> also compares
// Image::blank() with a save the game wrote on its first boot.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "fs_save.h"

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failures;
    }
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::filesystem::path erased_sav() {
    auto path = std::filesystem::temp_directory_path() / "fsr_save_test.sav";
    std::ofstream(path, std::ios::binary)
        .write(std::string(fsr::save::kImageSize, '\xFF').data(), fsr::save::kImageSize);
    return path;
}

bool header_is(const std::vector<std::uint8_t>& b, std::size_t at, std::uint16_t sum, const char* sig) {
    const std::uint16_t neg = static_cast<std::uint16_t>(-sum);
    return b[at] == (sum & 0xFF) && b[at + 1] == (sum >> 8) && b[at + 2] == (neg & 0xFF) &&
           b[at + 3] == (neg >> 8) && std::string(b.begin() + at + 4, b.begin() + at + 8) == sig;
}

bool marker_is(const std::vector<std::uint8_t>& b, std::size_t at, const char* sig) {
    return b[at] == 0xFF && b[at + 1] == 0xFF && b[at + 2] == 0xFF && b[at + 3] == 0xFF &&
           std::string(b.begin() + at + 4, b.begin() + at + 8) == sig;
}

// Header A of Four Swords file `slot` (game order, lower mirror).
std::size_t header_of(int slot) { return 0x70 + 0x20 * static_cast<std::size_t>(slot); }
std::size_t data_of(int slot) { return 0x580 + 0x500 * static_cast<std::size_t>(slot); }

// A header the game loads: sum + negation is 0x10000, so the sum is not 0.
bool loads_in_game(const std::vector<std::uint8_t>& b, int slot) {
    for (std::size_t base : {std::size_t{0}, std::size_t{0x1000}}) {
        const std::size_t at = base + header_of(slot);
        const unsigned sum = b[at] | (b[at + 1] << 8), neg = b[at + 2] | (b[at + 3] << 8);
        if (sum + neg != 0x10000 || std::string(b.begin() + at + 4, b.begin() + at + 8) != "S4FT") {
            return false;
        }
    }
    return true;
}

// `image`, with file `slot` as the build before the fix left it: "Dos" with the
// header the checksum gives (0x0000), or already marked INIT by the game.
std::vector<std::uint8_t> affected(const fsr::save::Image& image, int slot, bool dropped) {
    std::vector<std::uint8_t> b = image.bytes();
    for (std::size_t base : {std::size_t{0}, std::size_t{0x1000}}) {
        b[base + data_of(slot) + 0x0F] = 0;
        const std::size_t at = base + header_of(slot);
        for (int i = 0; i < 4; ++i) b[at + i] = dropped ? 0xFF : 0;
        const char* sig = dropped ? "INIT" : "S4FT";
        for (int i = 0; i < 4; ++i) b[at + 4 + i] = static_cast<std::uint8_t>(sig[i]);
    }
    for (std::size_t i = 0; i < b.size(); i += 8) std::reverse(b.begin() + i, b.begin() + i + 8);
    return b;  // .sav order
}

void write_file(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream(path, std::ios::binary | std::ios::trunc)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

// The game refuses a block whose checksum is 0 (DESIGN section 8.1); a new file
// named "Dos" is one.
// The portable layout: the files live in saves\ inside the program's folder, which may
// have spaces in its name. The folder is made when it is first needed, a .sav beside the
// ROM is left alone, and a folder that cannot take files is reported with its path and the
// reason. All on a throwaway tree.
void portable_tests() {
    using namespace fsr::save;
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "fsr portable test";
    std::error_code ec;
    fs::remove_all(root, ec);
    const fs::path program = root / "Pedestal alpha (copy)";
    const fs::path rom_dir = root / "roms";
    fs::create_directories(program);
    fs::create_directories(rom_dir);

    const fs::path save = portable_save_path(program);
    check(save == (program / "saves" / "four_swords_usa.sav").lexically_normal(),
          "the default .sav is saves\four_swords_usa.sav in the program's folder");
    check(extra_path(save) == (program / "saves" / "four_swords_usa.file4.sav").lexically_normal(),
          "file 4 sits beside it in saves\\");

    // A save beside the ROM, as the earlier candidate left it: never read or changed.
    const fs::path beside_rom = rom_dir / "zelda.sav";
    {
        std::ofstream out(beside_rom, std::ios::binary);
        out << "a player's save, not ours";
    }
    const auto beside_before = read_file(beside_rom);

    std::string why;
    check(can_write_beside(save, &why) && fs::is_directory(program / "saves"),
          "a writable place is accepted and its folder made");
    check(!fs::exists(program / "saves" / ".pedestal-write-test.tmp"),
          "the check leaves nothing behind");

    fs::remove_all(program / "saves", ec);
    auto first = Image::load(erased_sav());
    check(first && first->create(0, "One") && first->store(save) && fs::exists(save),
          "a first store makes the saves folder and the .sav");
    const Place fourth_at = place(save, 3);
    check(fourth_at.extra && fourth_at.path == extra_path(save), "file 4 is its own .sav");
    auto fourth = Image::load(erased_sav());
    check(fourth && fourth->create(fourth_at.slot, "Four") && fourth->store(fourth_at.path),
          "file 4 is saved in the saves folder too");
    // Close and reopen: nothing is held in memory, everything is read from the disk.
    const auto reopened = files(save);
    check(reopened[0].used && reopened[0].name == "One" && reopened[3].used &&
              reopened[3].name == "Four",
          "after reopening, files 1 and 4 are there");
    auto again = Image::load(fourth_at.path);
    check(again && again->rename(fourth_at.slot, "Vier") && again->store(fourth_at.path) &&
              files(save)[3].name == "Vier",
          "file 4 is changed after reopening and the change is kept");
    check(files(save)[0].name == "One", "changing file 4 leaves file 1 as it was");
    check(read_file(beside_rom) == beside_before, "the save beside the ROM was never touched");

    // A place that cannot take files: its parent is a file. Folder and reason come back.
    const fs::path blocker = root / "blocker";
    {
        std::ofstream out(blocker, std::ios::binary);
        out << "x";
    }
    const fs::path blocked = blocker / "saves" / "four_swords_usa.sav";
    std::string error;
    check(!can_write_beside(blocked, &error) && error.find("blocker") != std::string::npos &&
              error.find(": ") != std::string::npos,
          "an unusable folder is reported with its path and the reason");
    error.clear();
    check(first && !first->store(blocked, &error) && error.find("blocker") != std::string::npos,
          "storing there fails and names the folder");
    fs::remove_all(root, ec);
}

void zero_checksum_tests() {
    using namespace fsr::save;
    const auto folder = std::filesystem::temp_directory_path() / "fsr_zero_sum";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    const auto main_path = folder / "game.sav";
    const auto kept = folder / "game.before-repair.sav";

    auto base = Image::load(erased_sav());
    check(base && base->create(0, "One") && base->create(1, "Two") && base->create(2, "Three"),
          "three files to start from");
    if (!base) return;
    // "Dos" in each of the cartridge's files, new and renamed; file 4 is the
    // first one of its own .sav, so slot 0 covers it.
    for (int slot = 0; slot < kSlotCount; ++slot) {
        for (const bool renamed : {false, true}) {
            Image image = *base;
            check(renamed ? image.rename(slot, "Dos") : image.create(slot, "Dos"), "write Dos");
            check(loads_in_game(image.bytes(), slot), "the game can load Dos");
            check(image.slots()[slot].used && image.slots()[slot].name == "Dos", "the name is kept");
            check(image.bytes()[data_of(slot) + 0x0F] == 1 &&
                      image.bytes()[data_of(slot) + 0x0E] == 0,
                  "only the spare byte differs, and the name stays terminated");
            for (int other = 0; other < kSlotCount; ++other) {
                if (other == slot) continue;
                check(image.slots()[other].name == base->slots()[other].name, "the others stay");
            }
            const auto again = Image::from_sav(image.sav_bytes());
            check(again && !again->recovered() && again->bytes() == image.bytes(),
                  "a written Dos needs no recovery");
            check(image.rename(slot, "Duo") && image.bytes()[data_of(slot) + 0x0F] == 0,
                  "another name leaves no spare byte behind");
        }
    }

    // Affected saves, before and after the game dropped the file.
    for (const bool dropped : {false, true}) {
        for (int slot = 0; slot < kSlotCount; ++slot) {
            Image image = *base;
            image.create(slot, "Dos");
            const auto old = affected(image, slot, dropped);
            std::filesystem::remove(kept);
            write_file(main_path, old);
            auto loaded = Image::load(main_path);
            check(loaded && loaded->recovered_files() == (1u << slot), "the file is recovered");
            if (!loaded) continue;
            check(loaded->slots()[slot].name == "Dos" && loads_in_game(loaded->bytes(), slot),
                  "with its name and a header the game loads");
            check(loaded->bytes() == image.bytes(), "and nothing else changed");
            check(read_file(main_path) == old && !std::filesystem::exists(kept),
                  "loading writes nothing");
            check(loaded->rename((slot + 1) % kSlotCount, "Four") && loaded->store(main_path),
                  "a change to another file");
            check(read_file(kept) == old, "the save as it was is kept");
            const auto after = Image::load(main_path);
            check(after && !after->recovered() && after->slots()[slot].name == "Dos",
                  "the recovery reached the disk");
        }
    }

    // A second affected save does not replace the first copy; --slot's route.
    {
        Image image = *base;
        image.create(1, "Dos");
        const auto old = affected(image, 1, true);
        const auto first = read_file(kept);
        write_file(main_path, old);
        check(recover_on_disk(main_path), "recover on disk");
        check(read_file(kept) == first && read_file(folder / "game.before-repair-2.sav") == old,
              "each copy gets its own name");
        const auto now = read_file(main_path);
        check(recover_on_disk(main_path) && read_file(main_path) == now &&
                  !std::filesystem::exists(folder / "game.before-repair-3.sav"),
              "a good save is left alone");
        check(recover_on_disk(folder / "none.sav"), "no save, nothing to do");
    }

    // Local multiplayer's merge: a GBA that hands back an affected file.
    {
        Image image = *base;
        image.create(2, "Dos");
        const auto from = Image::from_sav(affected(image, 2, true));
        Image book = *base;
        if (from) book.copy_file(*from, 2);
        check(from && book.slots()[2].name == "Dos" && loads_in_game(book.bytes(), 2),
              "the merge brings the recovered file");
    }

    // An erased file stays erased, whatever its data adds up to.
    {
        Image image = *base;
        image.create(0, "Dos");
        auto bytes = affected(image, 0, false);
        auto erased = Image::from_sav(bytes);
        check(erased && erased->erase(0), "erase Dos");
        if (erased) {
            auto raw = erased->sav_bytes();
            const auto again = Image::from_sav(raw);
            check(again && !again->recovered() && !again->slots()[0].used, "DelF is not recovered");
        }
    }

    // File 4: the same writes in its own .sav; the main one is not touched.
    {
        write_file(main_path, base->sav_bytes());
        const Place at = place(main_path, 3);
        auto fourth = Image::load(erased_sav());
        check(fourth && fourth->create(at.slot, "Dos") && fourth->store(at.path) &&
                  files(main_path)[3].name == "Dos",
              "create Dos as file 4");
        check(fourth && fourth->rename(at.slot, "Four") && fourth->rename(at.slot, "Dos") &&
                  loads_in_game(fourth->bytes(), 0) && fourth->store(at.path),
              "rename file 4 to Dos");
        write_file(at.path, affected(*fourth, 0, true));
        check(files(main_path)[3].name == "Dos", "an affected file 4 is listed");
        check(recover_on_disk(at.path) &&
                  std::filesystem::exists(folder / "game.file4.before-repair.sav"),
              "and its copy is named after it");
        check(read_file(main_path) == base->sav_bytes(), "the main .sav stays byte for byte");

        // Regression: erasing file 4, and changing files 1-3, leave the other side alone.
        auto again = Image::load(at.path);
        check(again && again->erase(at.slot) && again->store(at.path), "erase file 4");
        check(read_file(main_path) == base->sav_bytes(), "erasing file 4 leaves files 1-3 as they were");
        check(!files(main_path)[3].used && files(main_path)[0].name == "One" &&
                  files(main_path)[1].name == "Two" && files(main_path)[2].name == "Three",
              "and they are still listed");
        const auto fourth_now = read_file(at.path);
        auto first_three = Image::load(main_path);
        check(first_three && first_three->rename(0, "Uno") && first_three->store(main_path),
              "rename file 1");
        check(read_file(at.path) == fourth_now, "changing files 1-3 leaves file 4's .sav as it was");
        write_file(main_path, base->sav_bytes());
    }

    // A store that fails leaves the .sav as it was, byte for byte, and returns an
    // error; once the cause is gone the same image is stored.
    {
        const auto tmp = std::filesystem::path(main_path.string() + ".tmp");
        const auto clean_copies = [&] {
            for (const char* name : {"game.before-repair.sav", "game.before-repair-2.sav",
                                     "game.before-repair-3.sav"}) {
                std::filesystem::remove(folder / name);
            }
        };

        // The copy kept before a repair cannot be made.
        Image image = *base;
        image.create(1, "Dos");
        const auto old = affected(image, 1, true);
        write_file(main_path, old);
        clean_copies();
        auto loaded = Image::load(main_path);
        check(loaded && loaded->recovered() && loaded->rename(2, "Four"), "a save that needs repair");
        if (loaded) {
            std::string error;
            store_faults().backup = true;
            check(!loaded->store(main_path, &error) && !error.empty(), "no backup, store() fails");
            store_faults().backup = false;
            check(read_file(main_path) == old, "no backup: the .sav is identical");
            check(!std::filesystem::exists(tmp) && !std::filesystem::exists(folder / "game.before-repair.sav"),
                  "no backup: nothing was written");
            check(loaded->store(main_path) && read_file(folder / "game.before-repair.sav") == old,
                  "without the fault the same image is stored, with its backup");
        }

        // The temporary file's flush or close fails, then it cannot be opened.
        write_file(main_path, base->sav_bytes());
        const auto good = read_file(main_path);
        Image changed = *base;
        check(changed.rename(0, "Uno"), "a change to store");
        std::string error;
        store_faults().close = true;
        check(!changed.store(main_path, &error) && !error.empty(), "failed close, store() fails");
        store_faults().close = false;
        check(read_file(main_path) == good && !std::filesystem::exists(tmp),
              "failed close: the .sav is identical and the temporary file is gone");

        if (loaded) {   // the same on the way that also makes a backup
            write_file(main_path, old);
            clean_copies();
            auto again = Image::load(main_path);
            // An earlier backup is there already; failed tries must leave it alone.
            const std::vector<std::uint8_t> earlier = {1, 2, 3, 4};
            const auto first_copy = folder / "game.before-repair.sav";
            write_file(first_copy, earlier);
            // A session asks again after a failure: each try must leave nothing behind.
            for (int attempt = 0; attempt < 3; ++attempt) {
                store_faults().close = true;
                check(again && !again->store(main_path, &error),
                      "failed close after a backup, store() fails");
                store_faults().close = false;
            }
            check(read_file(main_path) == old && !std::filesystem::exists(tmp),
                  "and the .sav is identical");
            check(read_file(first_copy) == earlier &&
                      !std::filesystem::exists(folder / "game.before-repair-2.sav"),
                  "repeated failures keep the earlier backup and leave no copy of their own");
            check(again && again->store(main_path) && read_file(first_copy) == earlier &&
                      read_file(folder / "game.before-repair-2.sav") == old &&
                      !std::filesystem::exists(folder / "game.before-repair-3.sav"),
                  "the try that works keeps one new copy beside the earlier backup");
            // A backup that cannot be made (forced) also leaves the earlier one alone.
            write_file(main_path, old);
            std::filesystem::remove(folder / "game.before-repair-2.sav");
            auto third = Image::load(main_path);
            store_faults().backup = true;
            check(third && !third->store(main_path, &error), "no backup, store() fails again");
            store_faults().backup = false;
            check(read_file(first_copy) == earlier && read_file(main_path) == old &&
                      !std::filesystem::exists(folder / "game.before-repair-2.sav"),
                  "and the earlier backup and the .sav are untouched");
        }

        write_file(main_path, good);
        std::filesystem::create_directories(tmp);   // a real failure: it cannot be opened
        check(!changed.store(main_path, &error) && read_file(main_path) == good,
              "an unusable temporary file: store() fails, the .sav is identical");
        std::filesystem::remove_all(tmp);
        check(changed.store(main_path) && !std::filesystem::exists(tmp) &&
                  files(main_path)[0].name == "Uno",
              "the cause gone, the same change is stored");
        clean_copies();

        // The temporary file cannot be put in place (forced): the .sav is identical,
        // the temporary file and this call's backup are gone.
        write_file(main_path, old);
        auto moved = Image::load(main_path);
        check(moved && moved->rename(2, "Four"), "a change to put in place");
        store_faults().rename = true;
        check(moved && !moved->store(main_path, &error) && !error.empty(), "failed rename, store() fails");
        store_faults().rename = false;
        check(read_file(main_path) == old && !std::filesystem::exists(tmp) &&
                  !std::filesystem::exists(folder / "game.before-repair.sav"),
              "failed rename: the .sav is identical, no temporary file, no copy left");
        clean_copies();

        // A .sav there that cannot be read when writing is not replaced; a path with no
        // file yet is a new save.
        const std::vector<std::uint8_t> unreadable = {9, 8, 7, 6, 5};   // not a save's size
        write_file(main_path, unreadable);
        check(!changed.store(main_path, &error) && read_file(main_path) == unreadable &&
                  !std::filesystem::exists(tmp),
              "an existing .sav that cannot be read: store() fails and the file is identical");
        const auto fresh = folder / "new.sav";
        std::filesystem::remove(fresh);
        check(changed.store(fresh) && files(fresh)[0].name == "Uno", "a path with no file is a new save");
        std::filesystem::remove(fresh);
    }

    // Every name of one or two grid characters can be loaded by the game.
    {
        Image image = *base;
        const auto& grid = name_characters();
        bool all = true;
        for (const auto& a : grid) {
            for (const auto& b : grid) {
                all = all && image.create(0, a + b) && loads_in_game(image.bytes(), 0);
            }
        }
        check(all, "no two-character name gets a checksum of 0");
    }
    std::filesystem::remove_all(folder);
}

}  // namespace

int main() {
    using namespace fsr::save;

    check(valid_name("ZZ"), "ZZ is valid");
    check(valid_name("Zelda"), "Zelda is valid");
    check(valid_name("Link!?"), "Link!? is valid");
    check(valid_name("\xC3\xA9l\xC3\xA8ve"), "\"eleve\" with accents is valid");
    check(valid_name("\xC5\x92uvre"), "OE ligature is valid");
    check(!valid_name(""), "empty name is invalid");
    check(!valid_name("Linkkkk"), "7 characters are invalid");
    check(!valid_name("Stra\xC3\x9F" "e"), "sharp s is not on the grid");
    check(!valid_name("\xC3\x81"), "A acute is not on the grid");
    check(!valid_name("a_b"), "underscore is not on the grid");
    check(!valid_name("\xC3"), "truncated UTF-8 is invalid");

    const auto& grid = name_characters();
    check(grid.size() == 112, "the name grid has 112 characters");
    bool grid_valid = true;
    for (const auto& c : grid) grid_valid = grid_valid && valid_name(c);
    check(grid_valid, "every grid character is a valid name");

    const auto path = erased_sav();
    auto image = Image::load(path);
    check(image.has_value(), "load an erased 8 KiB save");
    if (!image) return 1;

    check(image->create(0, "ZZ"), "create slot 1");
    const auto& b = image->bytes();
    for (std::size_t base : {std::size_t{0}, std::size_t{0x1000}}) {
        check(header_is(b, base + 0x70, 0xEAD7, "S4FT"), "ZZ header matches the game");
        check(b[base + 0x584] == 0x11 && b[base + 0x588] == 'Z' && b[base + 0x589] == 'Z' &&
                  b[base + 0x58A] == 0 && b[base + 0x5A4] == 1 && b[base + 0x5A5] == 1 &&
                  b[base + 0x5BF] == 3,
              "ZZ data matches the game");
        check(marker_is(b, base + 0x40, "INIT"),
              "new file resets the A Link to the Past part to INIT");
    }

    check(image->rename(0, "AAA"), "rename slot 1");
    check(header_is(image->bytes(), 0x70, 0xD22F, "S4FT"), "AAA header matches the game");
    check(!image->rename(1, "AAA"), "renaming an empty slot fails");
    check(!image->create(3, "AAA"), "slot 4 does not exist");

    check(image->store(path), "store");
    auto again = Image::load(path);
    check(again && again->bytes() == image->bytes(), "store/load round trip");
    if (again) {
        const auto slots = again->slots();
        check(slots[0].used && slots[0].name == "AAA", "slot 1 is AAA");
        check(!slots[1].used && !slots[2].used, "slots 2 and 3 are empty");
        check(again->create(2, "\xC5\x93uf"), "create slot 3 with a ligature");
        check(again->slots()[2].name == "\xC5\x93uf", "ligature round trip");
        check(again->erase(0), "erase slot 1");
        check(!again->slots()[0].used, "slot 1 is empty after erase");
        check(marker_is(again->bytes(), 0x1070, "DelF") && marker_is(again->bytes(), 0x40, "DelF"),
              "erase marks both parts DelF in both mirrors");

        // Local multiplayer (DESIGN section 10): merge one file, keep the rest.
        auto from = Image::from_sav(again->sav_bytes());
        check(from && from->bytes() == again->bytes(), "sav_bytes/from_sav round trip");
        auto merged = Image::load(path);
        if (from && merged) {
            check(from->rename(2, "Merged") && from->create(1, "Other"), "edit two files");
            merged->copy_file(*from, 2);
            const auto slots = merged->slots();
            check(slots[2].used && slots[2].name == "Merged", "copy_file brings file 3");
            check(!slots[1].used && slots[0].used && slots[0].name == "AAA",
                  "copy_file leaves files 1 and 2 alone");
        }
        check(!again->set_current_file(0), "set_current_file needs a valid system block");
    }
    // The 4th file: its own .sav beside the main one (fs_save.h).
    {
        check(extra_path(std::filesystem::path("a") / "zelda.sav") ==
                  std::filesystem::path("a") / "zelda.file4.sav",
              "the 4th file's .sav is named after the main one");
        const auto main_path = std::filesystem::temp_directory_path() / "fsr_four.sav";
        const auto fourth_path = extra_path(main_path);
        std::filesystem::remove(fourth_path);
        auto three = Image::load(erased_sav());
        check(three && three->create(0, "One") && three->create(1, "Two") &&
                  three->create(2, "Three") && three->store(main_path),
              "a save with three files");
        const auto before = read_file(main_path);
        for (int file = 0; file < kSlotCount; ++file) {
            const Place at = place(main_path, file);
            check(at.path == main_path && at.slot == file && !at.extra, "files 1-3 stay put");
        }
        const Place at = place(main_path, 3);
        check(at.path == fourth_path && at.slot == 0 && at.extra, "file 4 is apart");
        check(!files(main_path)[3].used, "no 4th file yet");
        auto fourth = Image::load(erased_sav());
        check(fourth && fourth->create(at.slot, "Four") && fourth->store(at.path),
              "create file 4");
        auto all = files(main_path);
        check(all[0].name == "One" && all[1].name == "Two" && all[2].name == "Three" &&
                  all[3].used && all[3].name == "Four",
              "all four are listed");
        check(fourth && fourth->rename(0, "Vier") && fourth->store(at.path) &&
                  files(main_path)[3].name == "Vier",
              "rename file 4");
        check(fourth && fourth->erase(0) && fourth->store(at.path), "erase file 4");
        all = files(main_path);
        check(!all[3].used && all[0].used && all[1].used && all[2].used,
              "erasing file 4 keeps the others");
        check(read_file(main_path) == before, "the main .sav is never touched for file 4");
        check(!Image::load(main_path)->create(3, "No"), "a .sav still has three files");
        std::filesystem::remove(main_path);
        std::filesystem::remove(fourth_path);
    }
    std::filesystem::remove(path);

    zero_checksum_tests();
    portable_tests();

    const char* rom_path = std::getenv("FSR_TEST_ROM");
    const char* fresh_path = std::getenv("FSR_TEST_FRESH_SAV");
    if (rom_path && fresh_path) {
        auto blank = Image::blank(read_file(rom_path));
        auto fresh = Image::load(fresh_path);
        check(blank && fresh && blank->bytes() == fresh->bytes(),
              "blank() matches the game's first-boot save");
        if (blank) {
            check(blank->set_current_file(2), "set the current file");
            check(blank->bytes()[0x0E4] == 2 && blank->bytes()[0x10E4] == 2,
                  "system block byte 4 holds it in both mirrors");
            auto reread = Image::from_sav(blank->sav_bytes());
            check(reread && !reread->set_current_file(3), "file 4 does not exist");
        }
    }

    if (g_failures == 0) std::printf("fs_save_test: all checks passed\n");
    return g_failures == 0 ? 0 : 1;
}
