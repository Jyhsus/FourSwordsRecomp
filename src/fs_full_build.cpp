// Linked into FourSwordsRecomp.exe, the game: the launcher knows it can run it.
#include "fs_prepare.h"

namespace fsr::prepare {
bool launcher_only() { return false; }
}  // namespace fsr::prepare
