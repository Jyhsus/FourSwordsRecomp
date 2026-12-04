// Linked only into "Pedestal.exe", the program of the option-B package (docs/DESIGN.md
// section 12): the launcher without the game. It says so, and stands in for the two
// symbols the generated code provides (dispatch table), which nothing reads here.
#include "fs_prepare.h"

namespace fsr::prepare {
bool launcher_only() { return true; }
}  // namespace fsr::prepare

extern "C" const unsigned kDispatchTableLen = 0;
extern "C" const unsigned long long kDispatchTable[2] = {0, 0};
