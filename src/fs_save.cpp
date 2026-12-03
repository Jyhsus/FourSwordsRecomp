#include "fs_save.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <system_error>
#include <utility>

// Reverse-engineered from the save code at 0x08067940-0x080681D0 and the
// file-select helpers at 0x080111F8-0x08011476; see docs/DESIGN.md section 8.1.

namespace fsr::save {
namespace {

constexpr std::uint16_t kNone = 0xFFFF;
constexpr std::size_t kMirror = 0x1000;
constexpr std::size_t kHeaderSize = 8;

struct Descriptor {
    std::uint16_t size, header_a, header_b, data_a, data_b;
};

// ROM table at 0x0814C654, 12 bytes per entry (last u16 unused).
constexpr Descriptor kDescriptors[8] = {
    {0x480, 0x40, kNone, 0x100, kNone},   // 0-2: A Link to the Past part of files 1-3
    {0x480, 0x50, kNone, 0x600, kNone},
    {0x480, 0x60, kNone, 0xB00, kNone},
    {0x020, kNone, kNone, 0x000, kNone},  // 3: cartridge signature string
    {0x040, 0x70, 0x80, 0x580, 0x5C0},    // 4-6: Four Swords file headers
    {0x040, 0x90, 0xA0, 0xA80, 0xAC0},
    {0x040, 0xB0, 0xC0, 0xF80, 0xFC0},
    {0x010, 0x20, 0x30, 0x0E0, 0x0F0},    // 7: system block, loaded to 0x03000000
};
constexpr int kFirstFileDescriptor = 4;
constexpr int kSystemDescriptor = 7;

// Signatures as stored (little-endian u32 at header + 4).
constexpr std::uint32_t kSigValid = 0x54463453u;  // "S4FT"
constexpr std::uint8_t kSigInit[4] = {'I', 'N', 'I', 'T'};
constexpr std::uint8_t kSigDeleted[4] = {'D', 'e', 'l', 'F'};

// Four Swords file header (0x40 bytes) fields written by file select.
constexpr std::size_t kVersionOffset = 0x04;  // 0x11
constexpr std::size_t kNameOffset = 0x08;     // 6 chars, zero-padded to 8
constexpr std::size_t kNameField = 8;
constexpr std::size_t kNewFileFlagsOffset = 0x24;  // 1, 1 on a new file
constexpr std::size_t kStatusOffset = 0x3F;   // 3 when written by the game

// The byte changed when a block's checksum would come out as 0 (write_valid):
// the second zero after a 6-character name in a file header, and the last name
// byte of the system block, which the game copies again from the file at boot.
constexpr std::size_t kSpareOffset = 0x0F;

// System block byte 4: the file AgbMain and mode 6 load.
constexpr std::size_t kCurrentFileOffset = 4;

// Player-ROM offsets of the fixed data a first boot writes (blank()).
constexpr std::size_t kRomSignature = 0x14C630;   // 0x20 bytes, descriptor 3
constexpr std::size_t kRomDefaultSystem = 0x14C6BC;  // 0x10 bytes, descriptor 7

std::uint16_t read16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

// 0x080679B0: sum of each u16 XOR the number of bytes left, before it.
std::uint16_t checksum(const std::uint8_t* data, std::size_t size) {
    std::uint32_t sum = 0;
    for (std::size_t left = size; left > 0; left -= 2, data += 2) {
        sum += read16(data) ^ static_cast<std::uint32_t>(left);
    }
    return static_cast<std::uint16_t>(sum);
}

void set_error(std::string* error, const std::string& text) {
    if (error) *error = text;
}

bool slot_in_range(int slot, std::string* error) {
    if (slot >= 0 && slot < kSlotCount) return true;
    set_error(error, "slot must be 1, 2 or 3");
    return false;
}

// cp1252 byte for a code point on the name-entry grid, or 0.
std::uint8_t grid_byte(char32_t c) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
        return static_cast<std::uint8_t>(c);
    }
    switch (c) {
    case ' ': case '!': case '\'': case ',': case '-': case '.': case ':': case '?':
        return static_cast<std::uint8_t>(c);
    case U'Œ': return 0x8C;  // Œ
    case U'œ': return 0x9C;  // œ
    }
    // Accented letters, identical in Latin-1 and cp1252. Upper case only has
    // the ones on the grid; lower case mirrors them at +0x20.
    static constexpr char32_t kUpper[] = {
        U'À', U'Â', U'Ä', U'Æ', U'Ç', U'È', U'É', U'Ê', U'Ë', U'Ì', U'Î', U'Ï',
        U'Ð', U'Ñ', U'Ò', U'Ô', U'Ö', U'Ù', U'Û', U'Ü'};
    for (char32_t u : kUpper) {
        if (c == u || c == u + 0x20) return static_cast<std::uint8_t>(c);
    }
    return 0;
}

char32_t grid_char(std::uint8_t b) {
    if (b == 0x8C) return U'Œ';
    if (b == 0x9C) return U'œ';
    return b;  // Latin-1 for everything else on the grid
}

// Minimal UTF-8 decoder; returns false on malformed input.
bool decode_utf8(std::string_view s, std::u32string& out) {
    out.clear();
    for (std::size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        int extra = c < 0x80 ? 0 : (c >> 5) == 0x6 ? 1 : (c >> 4) == 0xE ? 2 : (c >> 3) == 0x1E ? 3 : -1;
        if (extra < 0 || s.size() - i <= static_cast<std::size_t>(extra)) return false;
        char32_t cp = extra == 0 ? c : c & (0x3F >> extra);
        for (int k = 1; k <= extra; ++k) {
            const auto cc = static_cast<unsigned char>(s[i + k]);
            if ((cc & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (cc & 0x3F);
        }
        out.push_back(cp);
        i += extra + 1;
    }
    return true;
}

void append_utf8(std::string& out, char32_t c) {
    if (c < 0x80) {
        out.push_back(static_cast<char>(c));
    } else if (c < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (c >> 6)));
        out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xE0 | (c >> 12)));
        out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    }
}

bool encode_name(std::string_view utf8, std::uint8_t (&out)[kNameField], std::string* error) {
    std::u32string chars;
    if (!decode_utf8(utf8, chars) || chars.empty() || chars.size() > kNameMax) {
        set_error(error, "a name has 1 to 6 characters");
        return false;
    }
    std::memset(out, 0, sizeof(out));
    for (std::size_t i = 0; i < chars.size(); ++i) {
        out[i] = grid_byte(chars[i]);
        if (out[i] == 0) {
            set_error(error, "the name uses a character the game cannot show");
            return false;
        }
    }
    return true;
}

// What a valid header stores for this data: signature part + data part.
std::uint16_t block_sum(const std::uint8_t* data, std::size_t size) {
    std::uint8_t sig[4];
    std::memcpy(sig, &kSigValid, 4);
    return static_cast<std::uint16_t>(checksum(sig, 4) + checksum(data, size));
}

// The game's two checks. 0x08067F28 takes a header only if sum + negation is
// 0x10000 in 32 bits, so a sum of 0 is never valid; 0x08067E18 then compares
// sum, negation and signature with the data.
bool copy_valid(const std::vector<std::uint8_t>& image, std::size_t header,
                std::size_t data, std::size_t size) {
    const std::uint8_t* h = image.data() + header;
    std::uint32_t sig;
    std::memcpy(&sig, h + 4, 4);
    if (sig != kSigValid) return false;
    const std::uint16_t want = block_sum(image.data() + data, size);
    return want != 0 && read16(h) == want && read16(h) + read16(h + 2) == 0x10000;
}

// Same order the game reads in (0x08067CBC): A, B, then the mirror's A, B.
const std::uint8_t* find_valid(const std::vector<std::uint8_t>& image, int index) {
    const Descriptor& d = kDescriptors[index];
    for (std::size_t base : {std::size_t{0}, kMirror}) {
        if (d.header_a != kNone && copy_valid(image, base + d.header_a, base + d.data_a, d.size)) {
            return image.data() + base + d.data_a;
        }
        if (d.header_b != kNone && copy_valid(image, base + d.header_b, base + d.data_b, d.size)) {
            return image.data() + base + d.data_b;
        }
    }
    return nullptr;
}

// Writes copy A at both mirrors with a valid header, like 0x08067BBC when the
// EEPROM write succeeds. The game also writes a sum of 0, which it then refuses
// to load; here the spare byte is changed first, and any other value of that one
// byte gives another sum. Only for entries 4-7.
void write_valid(std::vector<std::uint8_t>& image, int index, const std::uint8_t* source) {
    const Descriptor& d = kDescriptors[index];
    std::vector<std::uint8_t> data(source, source + d.size);
    if (block_sum(data.data(), data.size()) == 0) data[kSpareOffset] ^= 1;
    std::uint8_t header[kHeaderSize];
    std::memcpy(header + 4, &kSigValid, 4);
    const std::uint16_t sum = block_sum(data.data(), data.size());
    const std::uint16_t neg = static_cast<std::uint16_t>(-sum);
    header[0] = sum & 0xFF; header[1] = sum >> 8;
    header[2] = neg & 0xFF; header[3] = neg >> 8;
    for (std::size_t base : {std::size_t{0}, kMirror}) {
        std::memcpy(image.data() + base + d.data_a, data.data(), d.size);
        std::memcpy(image.data() + base + d.header_a, header, kHeaderSize);
    }
}

// The data of a block the game lost, or would lose, to a sum of 0, else nullptr:
// its header still says valid with 0/0, or the game has already marked it INIT
// over data whose sum is 0. Erased blocks (DelF) are left alone.
const std::uint8_t* find_zero_sum(const std::vector<std::uint8_t>& image, int index) {
    const Descriptor& d = kDescriptors[index];
    for (std::size_t base : {std::size_t{0}, kMirror}) {
        for (const auto& [header, data] : {std::pair{d.header_a, d.data_a}, std::pair{d.header_b, d.data_b}}) {
            if (header == kNone) continue;
            const std::uint8_t* h = image.data() + base + header;
            const std::uint8_t* body = image.data() + base + data;
            if (block_sum(body, d.size) != 0) continue;
            std::uint32_t sig;
            std::memcpy(&sig, h + 4, 4);
            if (sig == kSigValid && read16(h) == 0 && read16(h + 2) == 0) return body;
            // A file only: the game writes INIT over a file it refused.
            if (index != kSystemDescriptor && std::memcmp(h + 4, kSigInit, 4) == 0 &&
                read16(h) == kNone && read16(h + 2) == kNone && body[kNameOffset] != 0) {
                return body;
            }
        }
    }
    return nullptr;
}

// Gives those blocks a header the game accepts, keeping name and data. Returns
// one bit per descriptor changed.
unsigned recover(std::vector<std::uint8_t>& image) {
    unsigned changed = 0;
    for (int index = kFirstFileDescriptor; index <= kSystemDescriptor; ++index) {
        if (find_valid(image, index)) continue;
        if (const std::uint8_t* data = find_zero_sum(image, index)) {
            const std::vector<std::uint8_t> copy(data, data + kDescriptors[index].size);
            write_valid(image, index, copy.data());
            changed |= 1u << index;
        }
    }
    return changed;
}

// INIT / DelF headers carry 0xFFFF in both checksum fields (0x0814C618).
void write_marker(std::vector<std::uint8_t>& image, int index, const std::uint8_t (&sig)[4]) {
    const Descriptor& d = kDescriptors[index];
    for (std::size_t base : {std::size_t{0}, kMirror}) {
        std::uint8_t* h = image.data() + base + d.header_a;
        std::memset(h, 0xFF, 4);
        std::memcpy(h + 4, sig, 4);
    }
}

}  // namespace

bool valid_name(std::string_view utf8) {
    std::uint8_t encoded[kNameField];
    return encode_name(utf8, encoded, nullptr);
}

const std::vector<std::string>& name_characters() {
    static const std::vector<std::string> chars = [] {
        std::vector<std::string> out;
        auto add = [&out](char32_t c) {
            std::string s;
            append_utf8(s, c);
            out.push_back(std::move(s));
        };
        for (char32_t c = 'A'; c <= 'Z'; ++c) add(c);
        for (char32_t c = 'a'; c <= 'z'; ++c) add(c);
        for (char32_t c = '0'; c <= '9'; ++c) add(c);
        for (char32_t c : std::u32string_view(U" '-:!?,.")) add(c);
        for (char32_t lower : {char32_t{0}, char32_t{0x20}}) {
            for (char32_t c = 0xC0; c <= 0xDC; ++c) {
                if (grid_byte(c + lower)) add(c + lower);
            }
            add(lower ? U'œ' : U'Œ');
        }
        return out;
    }();
    return chars;
}

std::optional<Image> Image::load(const std::filesystem::path& path, std::string* error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        set_error(error, "cannot open " + path.string());
        return std::nullopt;
    }
    std::vector<std::uint8_t> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (raw.size() != kImageSize) {
        set_error(error, path.string() + " is not an 8 KiB EEPROM save");
        return std::nullopt;
    }
    return from_sav(raw, error);
}

std::optional<Image> Image::from_sav(const std::vector<std::uint8_t>& sav, std::string* error) {
    if (sav.size() != kImageSize) {
        set_error(error, "not an 8 KiB EEPROM save");
        return std::nullopt;
    }
    std::vector<std::uint8_t> raw = sav;
    for (std::size_t i = 0; i < raw.size(); i += 8) std::reverse(raw.begin() + i, raw.begin() + i + 8);
    const unsigned changed = recover(raw);
    Image image(std::move(raw));
    image.recovered_ = changed;
    return image;
}

unsigned Image::recovered_files() const {
    return (recovered_ >> kFirstFileDescriptor) & ((1u << kSlotCount) - 1);
}

std::optional<Image> Image::blank(const std::vector<std::uint8_t>& rom, std::string* error) {
    if (rom.size() < kRomDefaultSystem + kDescriptors[kSystemDescriptor].size) {
        set_error(error, "ROM too small");
        return std::nullopt;
    }
    Image image(std::vector<std::uint8_t>(kImageSize, 0xFF));
    const Descriptor& sig = kDescriptors[3];
    for (std::size_t base : {std::size_t{0}, kMirror}) {
        std::memcpy(image.bytes_.data() + base + sig.data_a, rom.data() + kRomSignature, sig.size);
    }
    write_valid(image.bytes_, kSystemDescriptor, rom.data() + kRomDefaultSystem);
    for (int i = 0; i < kSlotCount; ++i) {
        write_marker(image.bytes_, i, kSigInit);
        write_marker(image.bytes_, kFirstFileDescriptor + i, kSigInit);
    }
    return image;
}

std::vector<std::uint8_t> Image::sav_bytes() const {
    std::vector<std::uint8_t> raw = bytes_;
    for (std::size_t i = 0; i < raw.size(); i += 8) std::reverse(raw.begin() + i, raw.begin() + i + 8);
    return raw;
}

StoreFaults& store_faults() {
    static StoreFaults faults;
    return faults;
}

bool Image::store(const std::filesystem::path& path, std::string* error) const {
    // A save that needs recovering is kept as it was before it is replaced. The copy
    // this call makes is removed again if a later step fails, so a caller that asks
    // again (a session retrying) does not pile up copies of the same file.
    std::filesystem::path made;
    const auto undo_copy = [&made] {
        if (made.empty()) return;
        std::error_code gone;
        std::filesystem::remove(made, gone);
    };
    // A .sav that is there but cannot be read now is never replaced (it may be a
    // good save held by something else, or damaged): that is an error. A path with
    // no file yet is a new save.
    const auto old = Image::load(path);
    if (!old) {
        std::error_code there_ec;
        const bool there = std::filesystem::exists(path, there_ec);
        if (there || there_ec) {
            set_error(error, "cannot read the existing " + path.string() + ", so it is not replaced");
            return false;
        }
    }
    if (old && old->recovered()) {
        std::error_code ec;
        std::filesystem::path kept;
        for (int n = 1; n == 1 || std::filesystem::exists(kept, ec); ++n) {
            kept = path.parent_path() / path.stem();
            kept += ".before-repair" + (n > 1 ? "-" + std::to_string(n) : std::string()) + ".sav";
        }
        const bool existed = std::filesystem::exists(kept, ec);   // just before the copy
        if (store_faults().backup || !std::filesystem::copy_file(path, kept, ec)) {
            // Only a copy this call may have started is removed: one that was already
            // there is an earlier backup and stays.
            if (!existed && ec != std::errc::file_exists) {
                std::error_code gone;
                std::filesystem::remove(kept, gone);
            }
            set_error(error, "cannot keep a copy of " + path.string() + ": " +
                                 (ec ? ec.message() : std::string("forced failure")));
            return false;
        }
        made = kept;
    }
    // The folder of a new save (the portable one, saves\ beside the program) is made
    // when it is first needed.
    if (path.has_parent_path()) {
        std::error_code made_ec;
        std::filesystem::create_directories(path.parent_path(), made_ec);
        if (made_ec) {
            undo_copy();
            set_error(error, "cannot create the folder " +
                                 std::filesystem::absolute(path.parent_path()).string() + ": " +
                                 made_ec.message());
            return false;
        }
    }
    const std::vector<std::uint8_t> raw = sav_bytes();
    std::filesystem::path tmp = path;
    tmp += ".tmp";
    {
        errno = 0;
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        const int open_errno = errno;
        out.write(reinterpret_cast<const char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
        // The data may still sit in the stream's buffer: the failure of a full disk
        // shows at the flush, so close first and judge after.
        out.close();
        if (!out || store_faults().close) {
            out.clear();
            std::error_code gone;
            std::filesystem::remove(tmp, gone);   // the .sav is untouched either way
            undo_copy();
            set_error(error, "cannot write " + std::filesystem::absolute(tmp).string() +
                                 (open_errno ? ": " + std::generic_category().message(open_errno)
                                             : std::string()));
            return false;
        }
    }
    std::error_code ec;
    if (store_faults().rename) {
        ec = std::make_error_code(std::errc::io_error);
    } else {
        std::filesystem::rename(tmp, path, ec);
    }
    if (ec) {
        std::error_code gone;
        std::filesystem::remove(tmp, gone);
        undo_copy();
        set_error(error, "cannot replace " + path.string() + ": " + ec.message());
        return false;
    }
    return true;
}

std::filesystem::path portable_save_path(const std::filesystem::path& program_folder) {
    return (program_folder / kPortableSave).lexically_normal();
}

bool can_write_beside(const std::filesystem::path& path, std::string* error) {
    std::filesystem::path folder = path.parent_path();
    if (folder.empty()) folder = ".";
    std::error_code ec;
    folder = std::filesystem::absolute(folder, ec);
    std::filesystem::create_directories(folder, ec);
    if (ec) {
        set_error(error, "cannot create the folder " + folder.string() + ": " + ec.message());
        return false;
    }
    const std::filesystem::path probe = folder / ".pedestal-write-test.tmp";
    errno = 0;
    std::ofstream out(probe, std::ios::binary | std::ios::trunc);
    const int open_errno = errno;
    out << 'x';
    out.close();
    if (!out) {
        std::error_code gone;
        std::filesystem::remove(probe, gone);
        set_error(error, "cannot write in the folder " + folder.string() +
                             (open_errno ? ": " + std::generic_category().message(open_errno)
                                         : std::string()));
        return false;
    }
    std::error_code gone;
    std::filesystem::remove(probe, gone);
    return true;
}

std::array<Slot, kSlotCount> Image::slots() const {
    std::array<Slot, kSlotCount> out{};
    for (int i = 0; i < kSlotCount; ++i) {
        const std::uint8_t* data = find_valid(bytes_, kFirstFileDescriptor + i);
        // In use = loaded and named, as file select checks it (0x080111F8).
        if (!data || data[kNameOffset] == 0) continue;
        out[i].used = true;
        for (std::size_t k = 0; k < kNameMax && data[kNameOffset + k]; ++k) {
            append_utf8(out[i].name, grid_char(data[kNameOffset + k]));
        }
    }
    return out;
}

bool Image::create(int slot, std::string_view utf8_name, std::string* error) {
    std::uint8_t name[kNameField];
    if (!slot_in_range(slot, error) || !encode_name(utf8_name, name, error)) return false;
    std::uint8_t data[0x40] = {};
    data[kVersionOffset] = 0x11;
    std::memcpy(data + kNameOffset, name, kNameField);
    data[kNewFileFlagsOffset] = 1;
    data[kNewFileFlagsOffset + 1] = 1;
    data[kStatusOffset] = 3;
    write_marker(bytes_, slot, kSigInit);
    write_valid(bytes_, kFirstFileDescriptor + slot, data);
    return true;
}

bool Image::rename(int slot, std::string_view utf8_name, std::string* error) {
    std::uint8_t name[kNameField];
    if (!slot_in_range(slot, error) || !encode_name(utf8_name, name, error)) return false;
    const std::uint8_t* current = find_valid(bytes_, kFirstFileDescriptor + slot);
    if (!current || current[kNameOffset] == 0) {
        set_error(error, "that slot is empty");
        return false;
    }
    std::uint8_t data[0x40];
    std::memcpy(data, current, sizeof(data));
    std::memcpy(data + kNameOffset, name, kNameField);
    write_valid(bytes_, kFirstFileDescriptor + slot, data);
    return true;
}

bool Image::erase(int slot, std::string* error) {
    if (!slot_in_range(slot, error)) return false;
    write_marker(bytes_, kFirstFileDescriptor + slot, kSigDeleted);
    write_marker(bytes_, slot, kSigDeleted);
    return true;
}

bool Image::set_current_file(int slot, std::string* error) {
    if (!slot_in_range(slot, error)) return false;
    const std::uint8_t* current = find_valid(bytes_, kSystemDescriptor);
    if (!current) {
        set_error(error, "the save has no valid system block");
        return false;
    }
    std::uint8_t data[0x10];
    std::memcpy(data, current, sizeof(data));
    data[kCurrentFileOffset] = static_cast<std::uint8_t>(slot);
    write_valid(bytes_, kSystemDescriptor, data);
    return true;
}

void Image::copy_file(const Image& from, int slot) {
    if (slot < 0 || slot >= kSlotCount) return;
    for (int index : {slot, kFirstFileDescriptor + slot}) {
        const Descriptor& d = kDescriptors[index];
        for (std::size_t base : {std::size_t{0}, kMirror}) {
            const auto copy = [&](std::uint16_t offset, std::size_t size) {
                if (offset == kNone) return;
                std::memcpy(bytes_.data() + base + offset, from.bytes_.data() + base + offset, size);
            };
            copy(d.header_a, kHeaderSize);
            copy(d.header_b, kHeaderSize);
            copy(d.data_a, d.size);
            copy(d.data_b, d.size);
        }
    }
}

std::filesystem::path extra_path(const std::filesystem::path& save) {
    std::filesystem::path path = save.parent_path() / save.stem();
    path += ".file4.sav";
    return path;
}

bool recover_on_disk(const std::filesystem::path& save, std::string* error) {
    const auto image = Image::load(save);
    return !image || !image->recovered() || image->store(save, error);
}

Place place(const std::filesystem::path& save, int file) {
    if (file == kSlotCount) return {extra_path(save), 0, true};
    return {save, file, false};   // a number out of range is refused by Image
}

std::array<Slot, kFileCount> files(const std::filesystem::path& save) {
    std::array<Slot, kFileCount> out{};
    if (const auto image = Image::load(save)) {
        const auto slots = image->slots();
        std::copy(slots.begin(), slots.end(), out.begin());
    }
    if (const auto image = Image::load(extra_path(save))) out[kSlotCount] = image->slots()[0];
    return out;
}

}  // namespace fsr::save
