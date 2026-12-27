#ifndef CORE_MACOS_SRC_CRASHREPORT_HPP
#define CORE_MACOS_SRC_CRASHREPORT_HPP

namespace Aps5Mac {

// Registers, the code address and the call chain on stderr for a fatal signal, then the signal's default action.
void InstallCrashReport();

}

#endif
