#include "fs_gl_notice.h"

#include <cstdio>

#include <SDL.h>

#include "fs_ui_prefs.h"

namespace fsr {

std::string gl_notice_title() {
    return ui::tr("OpenGL not available", "OpenGL no disponible");
}

std::string gl_notice_text(const std::string& detail) {
    std::string text = ui::tr(
        "FourSwordsRecomp needs OpenGL 3.3 and this computer does not provide it. "
        "Install or update the graphics driver and try again. In a virtual machine "
        "(such as Windows Sandbox) the graphics may not be available.",
        "FourSwordsRecomp necesita OpenGL 3.3 y este equipo no lo ofrece. "
        "Instala o actualiza el controlador de la tarjeta gr\xC3\xA1" "fica y vuelve a intentarlo. "
        "En una m\xC3\xA1quina virtual (como Windows Sandbox) los gr\xC3\xA1" "ficos pueden no estar disponibles.");
    if (!detail.empty()) {
        text += "\n\n";
        text += ui::tr("Detected: ", "Detectado: ");
        text += detail;
    }
    return text;
}

void report_gl_failure(const char* where, const char* detail) {
    const std::string found = detail ? detail : "";
    std::fprintf(stderr, "[fsr] %s: OpenGL 3.3 is not available (%s)\n", where ? where : "?",
                 found.empty() ? "renderer unknown" : found.c_str());
    // A failed box is not worth more than the log line above.
    (void)SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, gl_notice_title().c_str(),
                                   gl_notice_text(found).c_str(), nullptr);
}

}  // namespace fsr
