#pragma once
// fs_save.h — host-side view of the AZLE save (64 Kbit EEPROM, 8 KiB .sav).
//
// The cartridge's 3 file slots are the launcher's first 3 saves (docs/DESIGN.md
// section 8.1). This reads and edits them the way the game does: same
// checksum, same signatures, same two mirrors. Nothing here runs guest code.
//
// The launcher offers a 4th file. The format has no room for it (the table
// below and its mirror fill the EEPROM, and the game addresses 3 files), so it
// lives in a .sav of the same format next to the main one, in that .sav's first
// slot (place()). The main .sav is never changed for it.
//
// Layout (offsets in game byte order; the .sav stores every 8-byte EEPROM
// block reversed): a table of 8 descriptors at 0x0814C654 gives, per entry,
// the size, two 8-byte status headers (A, B) and two data copies (A, B).
// Each is written at its offset and again at offset + 0x1000. Copy B is only a
// fallback for a failed EEPROM write. Entries 4-6 are the Four Swords file
// headers (0x40 bytes, name at +8); entries 0-2 are the A Link to the Past
// data of the same files, which is shared with this one.

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fsr::save {

constexpr int kSlotCount = 3;                 // files in one .sav, as on the cartridge
constexpr int kFileCount = kSlotCount + 1;    // files offered to the player
constexpr std::size_t kNameMax = 6;       // characters, as on "ENTER A NAME"
constexpr std::size_t kImageSize = 0x2000;

struct Slot {
    bool used = false;
    std::string name;  // UTF-8
};

// True when every character is on the game's name-entry grid and the name
// has 1 to kNameMax characters.
bool valid_name(std::string_view utf8);

// Every character on the name-entry grid, one UTF-8 string each: upper case,
// lower case, digits, punctuation, then the accented letters.
const std::vector<std::string>& name_characters();

class Image {
public:
    // Reads a .sav. Fails on a missing file or a size other than kImageSize.
    static std::optional<Image> load(const std::filesystem::path& path,
                                     std::string* error = nullptr);
    // Same, from .sav bytes (GbaSave::eeprom_bytes()).
    //
    // The game refuses a block whose checksum is 0, and then marks that file
    // empty (DESIGN section 8.1). Both loads give such a file, or system block,
    // a checksum it accepts, keeping name and data, in memory only: recovered().
    static std::optional<Image> from_sav(const std::vector<std::uint8_t>& sav,
                                         std::string* error = nullptr);
    // The state the game writes on its first boot with an erased EEPROM. The
    // fixed strings come from the player's ROM, never from this repository.
    static std::optional<Image> blank(const std::vector<std::uint8_t>& rom,
                                      std::string* error = nullptr);

    // Replaces the file in one step. If the .sav at `path` needs recovering, it
    // is first copied to "<name>.before-repair.sav"; failing that, nothing is
    // written. The bytes go to "<name>.sav.tmp", which is flushed and closed; the
    // .sav is replaced only if all of that succeeded. On any failure the .sav
    // stays as it was, the temporary file is removed when it can be, and false
    // comes back with *error set. A .sav that exists but cannot be read now is never
    // replaced (error); a path with no file yet is a new save.
    bool store(const std::filesystem::path& path, std::string* error = nullptr) const;
    std::vector<std::uint8_t> sav_bytes() const;  // .sav order, for GbaSave

    bool recovered() const { return recovered_ != 0; }  // loading changed it
    unsigned recovered_files() const;                   // bit N: file N + 1

    std::array<Slot, kSlotCount> slots() const;

    // Same writes as the game's "ENTER A NAME" / "ERASE": a new file resets
    // the slot's A Link to the Past part to INIT; erasing marks both parts
    // deleted ("DelF") and leaves the old data in place.
    bool create(int slot, std::string_view utf8_name, std::string* error = nullptr);
    bool rename(int slot, std::string_view utf8_name, std::string* error = nullptr);
    bool erase(int slot, std::string* error = nullptr);

    // Sets the system block's current file (byte 4), which AgbMain loads.
    bool set_current_file(int slot, std::string* error = nullptr);

    // Copies one file's blocks (its A Link to the Past part and its Four
    // Swords header: status headers and data, both mirrors) from `from`.
    // Local multiplayer merges each GBA's own file back with it (section 10).
    void copy_file(const Image& from, int slot);

    const std::vector<std::uint8_t>& bytes() const { return bytes_; }  // game order

private:
    explicit Image(std::vector<std::uint8_t> bytes) : bytes_(std::move(bytes)) {}

    std::vector<std::uint8_t> bytes_;  // game order
    unsigned recovered_ = 0;           // one bit per descriptor changed on load
};

// Where one of the player's files is kept.
struct Place {
    std::filesystem::path path;   // the .sav that holds it
    int slot = 0;                 // its slot in that .sav
    bool extra = false;           // the 4th file's own .sav
};

// Test aid (tests/fs_save_test.cpp): makes the next store() calls fail at the
// step named, as a full disk or a locked folder would. Never set in the program.
// `close` is judged together with the stream's own state, so a real failed flush
// is not reproduced here: no portable way to force one (the unusable-temporary
// test in fs_save_test.cpp is the real failure that can be forced).
struct StoreFaults {
    bool backup = false;   // the copy kept before a repair
    bool close = false;    // the flush and close of the temporary file
    bool rename = false;   // putting the temporary file in the .sav's place
};
StoreFaults& store_faults();

// Writes a recovered .sav back, for a route that hands the file on disk to the
// game (--slot). True when there is nothing to do.
bool recover_on_disk(const std::filesystem::path& save, std::string* error = nullptr);

// Where the program keeps the player's files when no --save-path (and no
// game.toml, which is the development layout) says otherwise: saves\ inside the
// program's own folder, so a portable copy carries its saves with it. A .sav
// beside the ROM is neither read nor changed.
constexpr const char* kPortableSave = "saves/four_swords_usa.sav";
std::filesystem::path portable_save_path(const std::filesystem::path& program_folder);

// True if the folder of `path` exists or can be made and a file can be written
// in it. Otherwise false and *error names the folder and the reason, for the
// player. Leaves nothing behind but the folder.
bool can_write_beside(const std::filesystem::path& path, std::string* error = nullptr);

// The 4th file's .sav beside `save`: "name.sav" -> "name.file4.sav".
std::filesystem::path extra_path(const std::filesystem::path& save);
// File `file` (0 to kFileCount - 1) of the player whose main .sav is `save`.
Place place(const std::filesystem::path& save, int file);
// All of them as the two .sav files have them now; those of a missing or
// unreadable .sav are not in use.
std::array<Slot, kFileCount> files(const std::filesystem::path& save);

}  // namespace fsr::save
