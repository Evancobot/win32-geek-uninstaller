#pragma once
#include <windows.h>

namespace unst {

// Named-mutex single instance. Returns the registered message used to notify
// the existing instance; 0 when registration fails.
UINT SingleInstanceMessage();

// Creates the named mutex. Returns true when this is the first instance.
bool AcquireSingleInstance();

// Notifies the already running instance to bring its window forward.
void SignalExistingInstance();

} // namespace unst
