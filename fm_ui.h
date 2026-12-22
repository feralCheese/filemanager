// fm_ui - main window, menus and input dispatch (task 3.1).
#pragma once

#include "fm_cmd.h"

// Open the main window on the Workbench screen and run the event loop until
// the user quits. Returns 0 on a normal quit, nonzero if the window could not
// be opened. Needs IntuitionBase open.
int fm_ui_run(void);

// Whether cmd is currently enabled under its rule (also used by shortcuts,
// so a disabled command cannot be triggered from the keyboard either).
int fm_cmd_enabled(int cmd, const struct fm_ui_state *st);
