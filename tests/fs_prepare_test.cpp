// Pure parts of the option-B preparation (src/fs_prepare.cpp): no tools are run.
#include "fs_prepare.h"

#include <cstdio>
#include <fstream>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace fs = std::filesystem;
using namespace fsr::prepare;

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)

int main() {
    int d = -1, t = -1;
    CHECK(parse_ninja_status("[12/34] compile generated/x.cpp", &d, &t) && d == 12 && t == 34);
    CHECK(parse_ninja_status("[1/34] x", &d, &t) && d == 1 && t == 34);
    CHECK(!parse_ninja_status("compile [1/2]", &d, &t));
    CHECK(!parse_ninja_status("[a/2] x", &d, &t));
    CHECK(!parse_ninja_status("[1/] x", &d, &t));
    CHECK(!parse_ninja_status("", &d, &t));

    const fs::path dir = fs::temp_directory_path() / "fs_prepare_test dir";
    fs::remove_all(dir);
    fs::create_directories(dir / "previo");

    // Marker: only a complete, matching one counts.
    std::string why;
    CHECK(!is_ready(dir, "aaa", "b1", &why));          // nothing there
    { std::ofstream(dir / kProgramName, std::ios::binary) << "0123456789"; }
    CHECK(!is_ready(dir, "aaa", "b1", &why));          // program but no marker
    Stamp s; s.rom_sha1 = "aaa"; s.build = "b1"; s.exe_bytes = 10;
    s.exe_hash = file_digest(dir / kProgramName);
    CHECK(s.exe_hash.size() == 16);
    std::string err;
    CHECK(write_marker(dir, s, &err));
    CHECK(is_ready(dir, "aaa", "b1", &why));
    CHECK(!is_ready(dir, "bbb", "b1", &why));          // another ROM
    CHECK(!is_ready(dir, "aaa", "b2", &why));          // another build
    { std::ofstream(dir / kProgramName, std::ios::binary) << "01234567890"; }
    CHECK(!is_ready(dir, "aaa", "b1", &why));          // program changed since
    // Same size, one byte of content different: a damaged copy.
    { std::ofstream(dir / kProgramName, std::ios::binary) << "0123456789"; }
    CHECK(is_ready(dir, "aaa", "b1", &why));
    { std::ofstream(dir / kProgramName, std::ios::binary) << "0123456799"; }
    CHECK(!is_ready(dir, "aaa", "b1", &why));
    CHECK(why.find("damaged") != std::string::npos);
    CHECK(file_digest(dir / "nothing").empty());
    CHECK(file_digest(dir / kProgramName) != s.exe_hash);

#if defined(_WIN32)
    // The folder's lock: free, then held by another handle, then free again.
    CHECK(!busy(dir));
    HANDLE held = CreateFileW((dir / kLockName).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    CHECK(busy(dir));
    CloseHandle(held);
    CHECK(!busy(dir));
#endif

    // Manifest and ninja text.
    { std::ofstream(dir / kManifestName) << "head=fs_boot fs_save\ntail=main fs_full_build\nlibs=-lfoo -lbar\n"; }
    Link link;
    CHECK(read_manifest(dir / kManifestName, link, &err));
    CHECK(link.head.size() == 2 && link.tail.size() == 2 && link.libs == "-lfoo -lbar");
    CHECK(!read_manifest(dir / "no.txt", link, &err));
    const std::string text = ninja_text("C:/a b/g++.exe",
        {"recompiled_0001.cpp", "dispatch_table.cpp", "other.cpp"}, link, "out.exe");
    CHECK(text.find("build obj/recompiled_0001.obj: cxx_o1 generated/recompiled_0001.cpp") != std::string::npos);
    CHECK(text.find("build obj/other.obj: cxx_o3 generated/other.cpp") != std::string::npos);
    CHECK(text.find("build out.exe: link previo/obj/fs_boot.obj previo/obj/fs_save.obj obj/dispatch_table.obj "
                    "obj/recompiled_0001.obj") != std::string::npos);
    CHECK(text.find("previo/obj/main.obj previo/obj/fs_full_build.obj") != std::string::npos);
    CHECK(text.find("cxx = C:/a b/g++.exe") != std::string::npos);

    CHECK(free_space_problem(dir, 1).empty());
    CHECK(!free_space_problem(dir, ~0ull).empty());
    CHECK(auto_jobs() >= 1);
    CHECK(!launcher_only() || launcher_only());

    fs::remove_all(dir);
    std::printf(g_fail ? "fs_prepare: FAILED\n" : "fs_prepare: ok\n");
    return g_fail ? 1 : 0;
}
