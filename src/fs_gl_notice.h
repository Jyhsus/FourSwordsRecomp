#pragma once
// fs_gl_notice.h — the notice shown when the window has no usable OpenGL 3.3
// (no graphics driver, a virtual machine such as Windows Sandbox). The launcher
// and the standalone file screen both need OpenGL; before this, either ended
// with a crash (0xC0000005) or silently, with a log line nobody sees.

#include <string>

namespace fsr {

// Exit code of the program when it could not open its window for that reason
// (0 is a normal exit, 1 a bad command line).
constexpr int kExitNoOpenGL = 3;

// Title and body of the notice in the language tr() answers in
// (fs_ui_prefs.h). `detail` is the renderer and version found, or "" when
// they could not be read; it is added as one last line.
std::string gl_notice_title();
std::string gl_notice_text(const std::string& detail);

// Logs the failure to stderr and shows the notice in a message box. `where`
// names the screen ("launcher", "file screen") for the log. Returns when the
// player closes the box; never throws.
void report_gl_failure(const char* where, const char* detail);

}  // namespace fsr
