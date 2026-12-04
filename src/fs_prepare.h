#pragma once
// fs_prepare.h — option B: the game is made on the player's own PC from the
// player's own ROM (docs/DESIGN.md section 12). The package holds a launcher-only
// program ("Pedestal.exe": no game code linked) and portable tools (the ROM
// translator, a trimmed GCC, ninja, objects and libraries built in advance). The
// launcher's "Prepare the game" page runs a Job that translates the ROM, compiles
// the generated files, links FourSwordsRecomp.exe and cleans up; the next starts
// find the marker and go straight to that program.
//
// No SDL and no ImGui here: tests/fs_prepare_test.cpp checks the pure parts.
// The Job itself needs Windows (processes, job objects); elsewhere it fails with
// a message.

#include <atomic>
#include <chrono>
#include <functional>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace fsr::prepare {

// True in the launcher-only program (src/fs_launcher_only.cpp, which also stands
// in for the generated dispatch table), false in the game
// (src/fs_full_build.cpp).
bool launcher_only();

constexpr const char* kProgramName = "FourSwordsRecomp.exe";
constexpr const char* kPartialName = "FourSwordsRecomp.exe.parcial";
constexpr const char* kMarkerName = "preparado.txt";
constexpr const char* kLogName = "preparar.log";
constexpr const char* kLockName = "preparar.lock";
constexpr const char* kManifestName = "previo/enlace.txt";
// Free space the folder needs while preparing (the measured peak is about 800 MB).
constexpr std::uint64_t kNeededBytes = 1000ull * 1024 * 1024;

// ---- the marker: what a finished preparation leaves ---------------------------

struct Stamp {
    std::string rom_sha1;
    std::string build;            // the launcher-only program's own build (commit)
    std::uint64_t exe_bytes = 0;  // size of the program it made
    std::string exe_hash;         // file_digest() of it: a damaged copy of the same size is caught
};

// The prepared program is accepted only if the marker is there, was written for
// this ROM and this build, and the program has the size the marker recorded.
// `why`, when given, says in English what was missing.
bool is_ready(const std::filesystem::path& root, const std::string& rom_sha1,
              const std::string& build, std::string* why = nullptr);
bool write_marker(const std::filesystem::path& root, const Stamp& stamp, std::string* error);

// A 16-hex-digit digest of a whole file (64-bit word mixing, not cryptographic: it
// is there to catch damage, not tampering). "" when the file cannot be read.
std::string file_digest(const std::filesystem::path& file);

// True when another preparation holds the folder's lock (preparar.lock, kept open
// by a running Job and removed by the system when that process ends, however it ends).
bool busy(const std::filesystem::path& root);

// ---- pure parts ---------------------------------------------------------------

// "[12/34] compile generated/x.cpp" -> done 12, total 34.
bool parse_ninja_status(const std::string& line, int* done, int* total);

// previo/enlace.txt, written when the package is made:
//   head=<objects before the generated ones, no folder, no extension>
//   tail=<objects after them>
//   libs=<the libraries, as the link line takes them>
struct Link {
    std::vector<std::string> head, tail;
    std::string libs;
};
bool read_manifest(const std::filesystem::path& file, Link& link, std::string* error);

// The build.ninja text. `gxx` is the compiler's full path; `generated` the file
// names (no folder) in generated/; the program is built as `output`.
std::string ninja_text(const std::string& gxx, const std::vector<std::string>& generated,
                       const Link& link, const std::string& output);

// "" when `root` has `needed` bytes free; otherwise a sentence in English.
std::string free_space_problem(const std::filesystem::path& root, std::uint64_t needed);

// Compile jobs: the cores, but one per 2.5 GB of RAM (a compiler takes about 0.75 GB;
// the generated files are big), at least 1.
int auto_jobs();

// ---- the job ------------------------------------------------------------------

enum class Stage { Idle, Check, Translate, Compile, Link, Finish, Done, Failed, Cancelled };

struct Progress {
    Stage stage = Stage::Idle;
    int done = 0;            // Compile: files finished
    int total = 0;           //          of this many
    double seconds = 0.0;    // since the job started
    Stage failed_in = Stage::Idle;  // Failed: the stage that failed
    std::string error;       // Failed: what happened, in English, for the log and "Copy details"
    bool busy = false;       // Failed: another preparation holds this folder
};

struct Request {
    std::filesystem::path root;   // the folder of the executables
    std::filesystem::path rom;    // the player's ROM, read in place
    std::string rom_sha1;
    std::string build;
    int jobs = 0;                 // 0: auto_jobs()
};

class Job {
public:
    explicit Job(Request request);
    ~Job();   // cancels and waits
    Job(const Job&) = delete;
    Job& operator=(const Job&) = delete;

    void start();    // once
    void cancel();   // kills the tools, whatever they are doing
    bool running() const;
    Progress progress() const;

private:
    void run();
    void set(Stage stage, int done = 0, int total = 0);
    void fail(Stage in, const std::string& error);
    void log(const std::string& line);
    // Runs one tool with its output (stdout and stderr together) going to
    // `log_file` and, line by line, to `on_line`. False when it could not start.
    bool run_tool(const std::wstring& exe, const std::wstring& arguments,
                  const std::filesystem::path& log_file, int* exit_code, std::string* tail,
                  const std::function<void(const std::string&)>& on_line);
    void on_compile_line(const std::string& line);

    Request req_;
    std::thread thread_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> running_{false};
    mutable std::mutex mutex_;
    Progress progress_;
    std::chrono::steady_clock::time_point started_;
    void* tool_job_ = nullptr;   // the Windows job object of the tool running now
    int skipped_ = -1;           // files ninja found already built (a retry)
    int total_files_ = 0;
};

// Starts FourSwordsRecomp.exe from `root` with `arguments` and returns at once
// (the caller exits). False, with `error`, when it cannot be started.
bool start_prepared(const std::filesystem::path& root, const std::vector<std::string>& arguments,
                    std::string* error);

}  // namespace fsr::prepare
