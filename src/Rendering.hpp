#pragma once
namespace fwc {
// Call only at outer scheduler boundaries, never from an active draw hook.
void syncRunRendering();
// Clear immediately on scene teardown/loading; these only access an atomic.
void resetRunRendering();
bool runDrawingSuppressed();
}
