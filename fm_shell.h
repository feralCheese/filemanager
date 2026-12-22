// fm_shell - "CLI Here": open a new AmigaDOS CLI whose current directory
// is a given drawer (AmigaDOS paths only).
#pragma once

#include <exec/types.h>

// Open a new CLI window in dir. Returns 0, or FM_ERR_NOTFOUND when no
// NewCLI command can be found (C:NewCLI or c/NewCLI on a mounted volume),
// or another FM_ERR_*.
int fm_shell_cli_here(const char *dir);

// AmigaDOS IoErr() of the last failed Execute (diagnostics), 0 if none.
LONG fm_shell_last_ioerr(void);

// Short reason for the last failure, for the status line ("" if none).
const char *fm_shell_why(void);

// Start cmdline asynchronously (via C:Run) with dir as current directory,
// e.g. "SYS:Utilities/More \"Work:readme\"". Returns 0 or FM_ERR_*;
// fm_shell_why() explains a failure.
int fm_shell_run(const char *dir, const char *cmdline);
