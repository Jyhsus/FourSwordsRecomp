#include "fs_prepare.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <system_error>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace fsr::prepare {

namespace {

std::string read_text(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
    std::size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.substr(i);
}

// "key=value" lines.
std::string value_of(const std::string& text, const std::string& key) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.compare(0, key.size() + 1, key + "=") == 0) return trim(line.substr(key.size() + 1));
    }
    return std::string();
}

std::vector<std::string> words(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    std::string w;
    while (in >> w) out.push_back(w);
    return out;
}

#if defined(_WIN32)
std::wstring widen(const std::string& s) {
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
std::string utf8(const std::wstring& w) {
    if (w.empty()) return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
// A command-line argument, quoted for CreateProcess.
std::wstring quoted(const std::wstring& a) {
    if (!a.empty() && a.find_first_of(L" \t\"") == std::wstring::npos) return a;
    std::wstring out = L"\"";
    std::size_t backslashes = 0;
    for (wchar_t c : a) {
        if (c == L'\\') {
            ++backslashes;
        } else if (c == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
            backslashes = 0;
        } else {
            out.append(backslashes, L'\\');
            backslashes = 0;
            out.push_back(c);
        }
    }
    out.append(backslashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}
#endif

}  // namespace

// ---- marker ---------------------------------------------------------------------

bool is_ready(const fs::path& root, const std::string& rom_sha1, const std::string& build,
              std::string* why) {
    const auto no = [&](const char* reason) {
        if (why) *why = reason;
        return false;
    };
    std::error_code ec;
    const fs::path exe = root / kProgramName;
    if (!fs::is_regular_file(exe, ec)) return no("the prepared program is not there");
    const std::string text = read_text(root / kMarkerName);
    if (text.empty()) return no("no marker: a preparation did not finish");
    if (value_of(text, "rom_sha1") != rom_sha1) return no("prepared for another ROM");
    if (value_of(text, "build") != build) return no("prepared by another build of the launcher");
    const std::uintmax_t size = fs::file_size(exe, ec);
    if (ec || value_of(text, "exe_bytes") != std::to_string(size)) {
        return no("the prepared program is not the one the marker names");
    }
    // Same size, other content: a damaged copy. Hashing the file costs a read of it.
    const std::string recorded = value_of(text, "exe_hash");
    if (recorded.empty() || recorded != file_digest(exe)) {
        return no("the prepared program does not match its record (damaged or replaced)");
    }
    return true;
}

bool write_marker(const fs::path& root, const Stamp& stamp, std::string* error) {
    const fs::path tmp = root / (std::string(kMarkerName) + ".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        const std::time_t now = std::time(nullptr);
        char when[32] = {};
        std::tm tm_now{};
#if defined(_WIN32)
        localtime_s(&tm_now, &now);
#else
        localtime_r(&now, &tm_now);
#endif
        std::strftime(when, sizeof(when), "%Y-%m-%dT%H:%M:%S", &tm_now);
        out << "rom_sha1=" << stamp.rom_sha1 << "\nbuild=" << stamp.build
            << "\nexe_bytes=" << stamp.exe_bytes << "\nexe_hash=" << stamp.exe_hash
            << "\nprepared=" << when << "\n";
        out.flush();
        if (!out) {
            if (error) *error = "cannot write " + tmp.string();
            return false;
        }
    }
    std::error_code ec;
    fs::rename(tmp, root / kMarkerName, ec);
    if (ec) {
        if (error) *error = "cannot replace the marker: " + ec.message();
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

std::string file_digest(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::string();
    std::uint64_t h = 0xcbf29ce484222325ull;
    std::vector<char> buffer(1 << 20);
    std::uint64_t length = 0;
    while (in) {
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const std::size_t got = static_cast<std::size_t>(in.gcount());
        if (got == 0) break;
        std::size_t i = 0;
        for (; i + 8 <= got; i += 8) {
            std::uint64_t w;
            std::memcpy(&w, buffer.data() + i, 8);
            h = (h ^ w) * 0x100000001b3ull;
            h ^= h >> 29;
        }
        for (; i < got; ++i) h = (h ^ static_cast<unsigned char>(buffer[i])) * 0x100000001b3ull;
        length += got;
    }
    if (in.bad()) return std::string();
    h ^= length * 0x9e3779b97f4a7c15ull;
    char text[17];
    std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(h));
    return text;
}

#if defined(_WIN32)
namespace {
// The folder's lock: a file opened with no sharing. Windows removes it (and the
// lock) when the process ends, however it ends.
HANDLE take_lock(const fs::path& root, bool* held_by_other) {
    const fs::path file = root / kLockName;
    HANDLE h = INVALID_HANDLE_VALUE;
    // A lock file whose deletion is pending (its holder just closed it) answers "access denied" for
    // a moment: wait that out instead of reporting a folder that cannot be written to.
    for (int attempt = 0; attempt < 20; ++attempt) {
        h = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (h != INVALID_HANDLE_VALUE || GetLastError() != ERROR_ACCESS_DENIED) break;
        Sleep(25);
    }
    if (h == INVALID_HANDLE_VALUE && held_by_other) {
        *held_by_other = GetLastError() == ERROR_SHARING_VIOLATION;
    }
    return h;
}
}  // namespace
#endif

bool busy(const fs::path& root) {
#if defined(_WIN32)
    // Only looks: it never creates the file, and it shares everything, so it cannot make a window
    // that is starting a preparation fail to take the lock.
    HANDLE h = CreateFileW((root / kLockName).c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
        return false;
    }
    return GetLastError() == ERROR_SHARING_VIOLATION;
#else
    (void)root;
    return false;
#endif
}

// ---- pure parts -------------------------------------------------------------------

bool parse_ninja_status(const std::string& line, int* done, int* total) {
    if (line.size() < 5 || line[0] != '[') return false;
    std::size_t i = 1;
    int a = 0, b = 0;
    if (i >= line.size() || line[i] < '0' || line[i] > '9') return false;
    while (i < line.size() && line[i] >= '0' && line[i] <= '9') a = a * 10 + (line[i++] - '0');
    if (i >= line.size() || line[i] != '/') return false;
    ++i;
    if (i >= line.size() || line[i] < '0' || line[i] > '9') return false;
    while (i < line.size() && line[i] >= '0' && line[i] <= '9') b = b * 10 + (line[i++] - '0');
    if (i >= line.size() || line[i] != ']') return false;
    if (done) *done = a;
    if (total) *total = b;
    return true;
}

bool read_manifest(const fs::path& file, Link& link, std::string* error) {
    const std::string text = read_text(file);
    if (text.empty()) {
        if (error) *error = "cannot read " + file.string();
        return false;
    }
    link.head = words(value_of(text, "head"));
    link.tail = words(value_of(text, "tail"));
    link.libs = value_of(text, "libs");
    if (link.head.empty() || link.tail.empty() || link.libs.empty()) {
        if (error) *error = file.string() + " is incomplete";
        return false;
    }
    return true;
}

std::string ninja_text(const std::string& gxx, const std::vector<std::string>& generated,
                       const Link& link, const std::string& output) {
    std::string t;
    t += "cxx = " + gxx + "\n";
    t += "defs = -DGBARECOMP_ENABLE_MODS=1 -DGBARECOMP_HAVE_BIOS_RECOMP=1 -DGBARECOMP_HAVE_SDL2 "
         "-DGBARECOMP_RUNTIME_UI=1\n";
    t += "inc = -Iprevio/gbarecomp/src/armv4t "
         "-Iprevio/gbarecomp/external/arm-recomp-core/profiles/armv4t_gba\n";
    t += "rule cxx_o3\n  command = $cxx $defs $inc -O3 -DNDEBUG -std=gnu++20 -o $out -c $in\n"
         "  description = compile $in\n";
    t += "rule cxx_o1\n  command = $cxx $defs $inc -O3 -DNDEBUG -std=gnu++20 -O1 -g0 -o $out -c $in\n"
         "  description = compile $in\n";
    t += "rule link\n  command = $cxx -O3 -DNDEBUG -Wl,--stack,16777216 -o $out $objs $libs\n"
         "  description = link $out\n";
    std::vector<std::string> names = generated;
    std::sort(names.begin(), names.end());
    std::vector<std::string> shard_objs, dispatch, recompiled, symbol_map;
    for (const std::string& n : names) {
        const std::string base = n.substr(0, n.rfind('.'));
        const std::string obj = "obj/" + base + ".obj";
        // The big recompiled_NNNN.cpp shards are compiled cheaply (-O1), as the build does.
        bool shard = base.compare(0, 11, "recompiled_") == 0 && base.size() > 11 &&
                     std::all_of(base.begin() + 11, base.end(), [](char c) { return c >= '0' && c <= '9'; });
        t += "build " + obj + ": " + (shard ? "cxx_o1" : "cxx_o3") + " generated/" + n + "\n";
        shard_objs.push_back(obj);
        if (base.find("dispatch_table") != std::string::npos) dispatch.push_back(obj);
        else if (base.compare(0, 11, "recompiled_") == 0) recompiled.push_back(obj);
        else if (base.find("symbol_map") != std::string::npos) symbol_map.push_back(obj);
    }
    std::vector<std::string> all;
    for (const std::string& h : link.head) all.push_back("previo/obj/" + h + ".obj");
    all.insert(all.end(), dispatch.begin(), dispatch.end());
    all.insert(all.end(), recompiled.begin(), recompiled.end());
    all.insert(all.end(), symbol_map.begin(), symbol_map.end());
    for (const std::string& h : link.tail) all.push_back("previo/obj/" + h + ".obj");
    std::string joined;
    for (const std::string& o : all) joined += (joined.empty() ? "" : " ") + o;
    t += "build " + output + ": link " + joined + "\n  objs = " + joined + "\n  libs = " + link.libs + "\n";
    std::string shards;
    for (const std::string& o : shard_objs) shards += " " + o;
    t += "build shards: phony" + shards + "\n";
    return t;
}

std::string free_space_problem(const fs::path& root, std::uint64_t needed) {
    std::error_code ec;
    const fs::space_info info = fs::space(root, ec);
    if (ec) return std::string();   // cannot tell: let the tools try
    if (info.available >= needed) return std::string();
    std::ostringstream s;
    s << "Not enough free space in " << root.string() << ": about " << (needed / (1024 * 1024))
      << " MB are needed and " << (info.available / (1024 * 1024)) << " MB are free.";
    return s.str();
}

int auto_jobs() {
    int cores = static_cast<int>(std::thread::hardware_concurrency());
    if (cores < 1) cores = 1;
    double gb = 0.0;
#if defined(_WIN32)
    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    if (GlobalMemoryStatusEx(&mem)) gb = static_cast<double>(mem.ullTotalPhys) / (1024.0 * 1024.0 * 1024.0);
#endif
    if (gb <= 0.0) return std::max(1, cores / 2);
    return std::max(1, std::min(cores, static_cast<int>(gb / 2.5)));
}

// ---- the job ----------------------------------------------------------------------

Job::Job(Request request) : req_(std::move(request)) {}

Job::~Job() {
    cancel();
    if (thread_.joinable()) thread_.join();
}

void Job::start() {
    if (running_.exchange(true)) return;
    started_ = std::chrono::steady_clock::now();
    thread_ = std::thread([this] { run(); });
}

bool Job::running() const { return running_.load(); }

Progress Job::progress() const {
    std::lock_guard<std::mutex> lock(mutex_);
    Progress p = progress_;
    if (p.stage != Stage::Idle && p.stage != Stage::Done && p.stage != Stage::Failed &&
        p.stage != Stage::Cancelled) {
        p.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count();
    }
    return p;
}

void Job::set(Stage stage, int done, int total) {
    std::lock_guard<std::mutex> lock(mutex_);
    progress_.stage = stage;
    progress_.done = done;
    progress_.total = total;
    if (stage == Stage::Done || stage == Stage::Cancelled || stage == Stage::Failed) {
        progress_.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count();
    }
}

void Job::fail(Stage in, const std::string& error) {
    log("FAILED in stage " + std::to_string(static_cast<int>(in)) + ": " + error);
    std::lock_guard<std::mutex> lock(mutex_);
    progress_.stage = Stage::Failed;
    progress_.failed_in = in;
    progress_.error = error;
    progress_.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count();
}

void Job::log(const std::string& line) {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const std::time_t t = system_clock::to_time_t(now);
    std::tm tm_now{};
#if defined(_WIN32)
    localtime_s(&tm_now, &t);
#else
    localtime_r(&t, &tm_now);
#endif
    char when[16] = {};
    std::strftime(when, sizeof(when), "%H:%M:%S", &tm_now);
    const long ms = static_cast<long>(duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000);
    char stamp[24] = {};
    std::snprintf(stamp, sizeof(stamp), "%s.%03ld ", when, ms);
    std::ofstream out(req_.root / kLogName, std::ios::app | std::ios::binary);
    out << stamp << line << "\n";
    std::fprintf(stderr, "[prepare] %s\n", line.c_str());
}

void Job::cancel() {
    cancel_ = true;
#if defined(_WIN32)
    std::lock_guard<std::mutex> lock(mutex_);
    if (tool_job_) TerminateJobObject(static_cast<HANDLE>(tool_job_), 1);
#endif
}

void Job::on_compile_line(const std::string& line) {
    int done = 0, total = 0;
    if (!parse_ninja_status(line, &done, &total)) return;
    // After a cancelled run ninja counts only what is left: add what it skipped.
    if (skipped_ < 0) skipped_ = std::max(0, total_files_ - total);
    set(Stage::Compile, std::min(total_files_, skipped_ + done), total_files_);
}

bool Job::run_tool(const std::wstring& exe, const std::wstring& arguments, const fs::path& log_file,
                   int* exit_code, std::string* tail,
                   const std::function<void(const std::string&)>& on_line) {
#if defined(_WIN32)
    // The tool's own DLLs live next to it; only this child sees them.
    const std::wstring tools = (req_.root / L"herramientas" / L"mingw64" / L"bin").wstring();
    wchar_t sysroot[MAX_PATH] = {};
    GetEnvironmentVariableW(L"SystemRoot", sysroot, MAX_PATH);
    const std::wstring path = tools + L";" + sysroot + L"\\system32;" + sysroot;
    std::wstring env;
    if (wchar_t* block = GetEnvironmentStringsW()) {
        for (const wchar_t* p = block; *p; p += wcslen(p) + 1) {
            if (_wcsnicmp(p, L"PATH=", 5) == 0) continue;
            env.append(p, wcslen(p) + 1);
        }
        FreeEnvironmentStringsW(block);
    }
    env += L"PATH=" + path;
    env.push_back(L'\0');
    env.push_back(L'\0');

    SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE read_end = nullptr, write_end = nullptr;
    if (!CreatePipe(&read_end, &write_end, &inherit, 0)) return false;
    SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                             OPEN_EXISTING, 0, nullptr);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul;
    si.hStdOutput = write_end;
    si.hStdError = write_end;
    PROCESS_INFORMATION pi{};
    std::wstring command = quoted(exe) + (arguments.empty() ? L"" : L" " + arguments);
    const std::wstring cwd = req_.root.wstring();
    const BOOL created = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE,
                                        CREATE_SUSPENDED | CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
                                        env.data(), cwd.c_str(), &si, &pi);
    CloseHandle(write_end);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!created) {
        CloseHandle(read_end);
        return false;
    }
    // One job object per tool: cancelling it ends the tool and everything it started.
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
        if (!AssignProcessToJobObject(job, pi.hProcess)) {
            CloseHandle(job);
            job = nullptr;
        }
    }
    if (!job) {   // Cancel could not reach this tool: do not run it
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        CloseHandle(read_end);
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        tool_job_ = job;
        if (cancel_ && job) TerminateJobObject(job, 1);
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);

    std::ofstream out(log_file, std::ios::binary | std::ios::trunc);
    std::vector<std::string> last;
    std::string pending;
    char buffer[4096];
    DWORD got = 0;
    const auto line_done = [&](std::string line) {
        out << line << "\n";
        if (!trim(line).empty()) {
            last.push_back(line);
            if (last.size() > 12) last.erase(last.begin());
        }
        if (on_line) on_line(line);
    };
    while (ReadFile(read_end, buffer, sizeof(buffer), &got, nullptr) && got > 0) {
        for (DWORD i = 0; i < got; ++i) {
            if (buffer[i] == '\n' || buffer[i] == '\r') {
                if (!pending.empty()) line_done(std::move(pending));
                pending.clear();
            } else {
                pending.push_back(buffer[i]);
            }
        }
    }
    if (!pending.empty()) line_done(pending);
    CloseHandle(read_end);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        tool_job_ = nullptr;
    }
    if (job) CloseHandle(job);
    if (exit_code) *exit_code = static_cast<int>(code);
    if (tail) {
        tail->clear();
        for (const std::string& l : last) *tail += (tail->empty() ? "" : "\n") + l;
    }
    return true;
#else
    (void)exe; (void)arguments; (void)log_file; (void)exit_code; (void)tail; (void)on_line;
    return false;
#endif
}

void Job::run() {
    const fs::path root = req_.root;
    std::error_code ec;
    log("== preparation starts; folder " + root.string());
    set(Stage::Check);

    const auto cancelled = [&]() {
        if (!cancel_) return false;
        log("== cancelled");
        set(Stage::Cancelled);
        return true;
    };
    struct Done {
        std::atomic<bool>& flag;
        ~Done() { flag = false; }
    } done_guard{running_};

#if !defined(_WIN32)
    fail(Stage::Check, "Preparing the game is only available on Windows in this version.");
    return;
#else
    // One preparation per folder: a second Pedestal finds the lock taken.
    bool other = false;
    struct Lock {
        HANDLE h;
        ~Lock() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
    } lock{take_lock(root, &other)};
    if (lock.h == INVALID_HANDLE_VALUE) {
        {
            std::lock_guard<std::mutex> guard(mutex_);
            progress_.busy = other;
        }
        fail(Stage::Check, other ? "Another preparation is already running in this folder."
                                 : "The folder cannot be written to: " + root.string());
        return;
    }
    // A preparation that does not finish must never look finished.
    fs::remove(root / kMarkerName, ec);
    if (fs::exists(root / kMarkerName, ec)) {
        fail(Stage::Check, "The previous record of a prepared game cannot be removed: " +
                               (root / kMarkerName).string());
        return;
    }

    // ---- 1. what is needed is there ----
    if (const std::string space = free_space_problem(root, kNeededBytes); !space.empty()) {
        fail(Stage::Check, space);
        return;
    }
    const fs::path recompile = root / "herramientas" / "gba_recompile.exe";
    const fs::path gxx = root / "herramientas" / "mingw64" / "bin" / "g++.exe";
    const fs::path ninja = root / "herramientas" / "mingw64" / "bin" / "ninja.exe";
    for (const fs::path& need : {recompile, gxx, ninja, root / "datos" / "game.toml", root / kManifestName}) {
        if (!fs::is_regular_file(need, ec)) {
            fail(Stage::Check, "The package is incomplete: " + need.string() + " is missing.");
            return;
        }
    }
    Link link;
    std::string problem;
    if (!read_manifest(root / kManifestName, link, &problem)) {
        fail(Stage::Check, problem);
        return;
    }
    {
        std::ifstream rom(req_.rom, std::ios::binary);
        if (!rom) {
            fail(Stage::Check, "The ROM cannot be read: " + req_.rom.string());
            return;
        }
    }
    if (cancelled()) return;

    // ---- 2. translate (a retry keeps a translation that finished) ----
    const fs::path generated = root / "generated";
    const fs::path ok_mark = generated / ".listo";
    const auto count_generated = [&]() {
        std::vector<std::string> names;
        for (const auto& e : fs::directory_iterator(generated, ec)) {
            if (e.is_regular_file(ec) && e.path().extension() == ".cpp") names.push_back(e.path().filename().string());
        }
        return names;
    };
    std::vector<std::string> names;
    if (fs::is_regular_file(ok_mark, ec) && value_of(read_text(ok_mark), "rom_sha1") == req_.rom_sha1 &&
        value_of(read_text(ok_mark), "build") == req_.build) {
        names = count_generated();
    }
    if (names.empty()) {
        set(Stage::Translate);
        fs::remove_all(generated, ec);
        fs::create_directories(generated, ec);
        std::wstring args = L"--rom " + quoted(req_.rom.wstring()) + L" --config datos\\game.toml";
        for (const char* n : {"AZLE_symbols.toml", "AZLE_data_pointers.toml"}) {
            if (fs::is_regular_file(root / "datos" / "symbols" / n, ec)) {
                args += L" --config " + quoted(widen(std::string("datos\\symbols\\") + n));
            }
        }
        if (fs::is_regular_file(root / "datos" / "symbols" / "imported_symbols.tsv", ec)) {
            args += L" --symbols datos\\symbols\\imported_symbols.tsv";
        }
        args += L" --out generated --max-functions 65536";
        log("== translate the ROM");
        int code = -1;
        std::string tail;
        if (!run_tool(recompile.wstring(), args, root / "preparar-traducir.log", &code, &tail, nullptr)) {
            fail(Stage::Translate, "The ROM translator could not be started.");
            return;
        }
        if (cancelled()) return;
        if (code != 0) {
            fail(Stage::Translate, "The ROM translator ended with code " + std::to_string(code) +
                                       (tail.empty() ? "" : ":\n" + tail));
            return;
        }
        names = count_generated();
        if (names.empty()) {
            fail(Stage::Translate, "The ROM translator produced no files.");
            return;
        }
        std::ofstream(ok_mark, std::ios::binary | std::ios::trunc) << "rom_sha1=" << req_.rom_sha1 << "\nbuild=" << req_.build << "\n";
        log("generated " + std::to_string(names.size()) + " files");
    }
    if (cancelled()) return;

    // ---- 3. compile ----
    total_files_ = static_cast<int>(names.size());
    skipped_ = -1;
    {
        // The compiler is found through the tools' folder at the front of PATH (run_tool):
        // no path with spaces ever reaches the build rules.
        const std::string text = ninja_text("g++", names, link, kPartialName);
        std::ofstream out(root / "build.ninja", std::ios::binary | std::ios::trunc);
        out << text;
        if (!out) {
            fail(Stage::Compile, "Cannot write build.ninja in " + root.string());
            return;
        }
    }
    fs::create_directories(root / "obj", ec);
    int jobs = req_.jobs > 0 ? req_.jobs : auto_jobs();
    set(Stage::Compile, 0, total_files_);
    log("== compile " + std::to_string(total_files_) + " files, " + std::to_string(jobs) + " at a time");
    {
        int code = -1;
        std::string tail;
        const std::wstring args = L"-f build.ninja -j " + std::to_wstring(jobs) + L" shards";
        if (!run_tool(ninja.wstring(), args, root / "preparar-compilar.log", &code, &tail,
                      [this](const std::string& l) { on_compile_line(l); })) {
            fail(Stage::Compile, "The build tool could not be started.");
            return;
        }
        if (cancelled()) return;
        if (code != 0) {
            fail(Stage::Compile, "Compiling ended with code " + std::to_string(code) +
                                     (tail.empty() ? "" : ":\n" + tail));
            return;
        }
    }
    set(Stage::Compile, total_files_, total_files_);

    // ---- 4. link (into a partial name: only a finished link becomes the program) ----
    set(Stage::Link);
    log("== link");
    fs::remove(root / kPartialName, ec);
    {
        int code = -1;
        std::string tail;
        const std::wstring args = L"-f build.ninja " + widen(kPartialName);
        if (!run_tool(ninja.wstring(), args, root / "preparar-enlazar.log", &code, &tail, nullptr)) {
            fail(Stage::Link, "The build tool could not be started.");
            return;
        }
        if (cancelled()) return;
        if (code != 0) {
            fail(Stage::Link, "Linking ended with code " + std::to_string(code) +
                                  (tail.empty() ? "" : ":\n" + tail));
            return;
        }
    }

    // ---- 5. finish: the program, then the marker, last ----
    set(Stage::Finish);
    log("== finish");
    fs::remove(root / kProgramName, ec);
    fs::rename(root / kPartialName, root / kProgramName, ec);
    if (ec) {
        fail(Stage::Finish, "Cannot put the program in place: " + ec.message());
        return;
    }
    fs::remove_all(generated, ec);
    fs::remove_all(root / "obj", ec);
    for (const char* n : {"build.ninja", ".ninja_log", ".ninja_deps"}) fs::remove(root / n, ec);
    Stamp stamp;
    stamp.rom_sha1 = req_.rom_sha1;
    stamp.build = req_.build;
    stamp.exe_bytes = static_cast<std::uint64_t>(fs::file_size(root / kProgramName, ec));
    stamp.exe_hash = file_digest(root / kProgramName);
    if (ec || stamp.exe_hash.empty()) {
        fail(Stage::Finish, "The new program cannot be read back: " + (root / kProgramName).string());
        return;
    }
    std::string error;
    if (!write_marker(root, stamp, &error)) {
        fail(Stage::Finish, error);
        return;
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started_).count();
    char total[32] = {};
    std::snprintf(total, sizeof(total), "%.1f", seconds);
    log(std::string("== done in ") + total + " s");
    set(Stage::Done);
#endif
}

// ---- hand-off ---------------------------------------------------------------------

bool start_prepared(const fs::path& root, const std::vector<std::string>& arguments, std::string* error) {
#if defined(_WIN32)
    const fs::path exe = root / kProgramName;
    std::wstring command = quoted(exe.wstring());
    for (const std::string& a : arguments) command += L" " + quoted(widen(a));
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    const std::wstring cwd = root.wstring();
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_UNICODE_ENVIRONMENT,
                        nullptr, cwd.c_str(), &si, &pi)) {
        if (error) *error = "cannot start " + exe.string() + " (error " + std::to_string(GetLastError()) + ")";
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
#else
    (void)root; (void)arguments;
    if (error) *error = "not available on this system";
    return false;
#endif
}

}  // namespace fsr::prepare
