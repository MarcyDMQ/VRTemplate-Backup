#pragma once

// Called only during engine/module shutdown, never when a PIE session ends.
void ShutdownSerialWorkers();
