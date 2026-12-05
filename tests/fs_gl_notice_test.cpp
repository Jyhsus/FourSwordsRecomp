// fs_gl_notice_test.cpp — the notice shown when the window has no OpenGL 3.3
// (src/fs_gl_notice.h). Only the texts and the exit code: the message box itself
// needs a screen and is checked in Windows Sandbox (docs/DESIGN.md section 12).
//
//   ctest --test-dir build -R fs_gl_notice

#include <cstdio>
#include <string>

#include "fs_gl_notice.h"
#include "fs_ui_prefs.h"

namespace {

int failures = 0;

void check(bool ok, const char* what, int line) {
    if (ok) return;
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++failures;
}
#define CHECK(x) check((x), #x, __LINE__)

bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

}  // namespace

int main() {
    using fsr::ui::Language;

    // 0 is a normal exit and 1 a bad command line: the notice has its own code.
    CHECK(fsr::kExitNoOpenGL != 0 && fsr::kExitNoOpenGL != 1);

    fsr::ui::set_language(Language::English);
    CHECK(fsr::gl_notice_title() == "OpenGL not available");
    const std::string en = fsr::gl_notice_text("GDI Generic, OpenGL 1.1.0");
    CHECK(has(en, "OpenGL 3.3"));
    CHECK(has(en, "graphics driver"));
    CHECK(has(en, "Detected: GDI Generic, OpenGL 1.1.0"));
    CHECK(!has(en, "tarjeta"));

    fsr::ui::set_language(Language::Spanish);
    CHECK(fsr::gl_notice_title() == "OpenGL no disponible");
    const std::string es = fsr::gl_notice_text("GDI Generic, OpenGL 1.1.0");
    CHECK(has(es, "OpenGL 3.3"));
    CHECK(has(es, "controlador de la tarjeta gr\xC3\xA1" "fica"));
    CHECK(has(es, "Detectado: GDI Generic, OpenGL 1.1.0"));
    CHECK(!has(es, "graphics driver"));

    // No renderer read: no "Detected" line, and the body still ends cleanly.
    const std::string none = fsr::gl_notice_text("");
    CHECK(!has(none, "Detectado"));
    CHECK(!none.empty() && none.back() == '.');

    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("fs_gl_notice: ok\n");
    return 0;
}
