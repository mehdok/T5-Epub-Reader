#pragma once

// Called only by the display task. Returns zero when a reading is unavailable.
int battery_module_read_mv(void);
