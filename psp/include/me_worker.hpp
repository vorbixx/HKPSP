#pragma once
namespace hkpsp {
// Media Engine worker for hk3ds::parallelSplit (user 2026-12-04, option 1). Needs a CFW that allows
// loading the libme-core kernel helper; on failure the hook stays unset and work runs on the main CPU.
// Returns the libme-core table id (>=0) when the ME answered, a negative value otherwise.
int startMediaEngine();
// Halts the ME so PSPLINK can reset and the system can exit cleanly.
void stopMediaEngine();
}
