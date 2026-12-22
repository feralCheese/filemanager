// fm_assoc - how to open a file (task 5.3): the Workbench 1.3-era way,
// from its <name>.info icon via icon.library.
#pragma once

enum fm_assoc {
	FM_ASSOC_NONE,    // no usable .info: ask the user
	FM_ASSOC_TOOL,    // a program: run it
	FM_ASSOC_PROJECT, // a project: run its default tool on it
	FM_ASSOC_NOLIB,   // icon.library unavailable (KS1.3: it is in LIBS:)
	FM_ASSOC_DRAWER,  // a drawer (or trashcan) icon: open path as a drawer
	FM_ASSOC_DISK,    // a disk icon: open the volume path is on
};

// Look up path's icon (<path>.info). For TOOL/PROJECT, cmd receives the
// command line to run (max bytes), e.g. "SYS:Utilities/More \"Work:readme\"".
// DRAWER/DISK only matter when path came from an X.info file the user
// opened: Workbench treats the icon itself as the object.
int fm_assoc_lookup(const char *path, char *cmd, int max);

// For the Properties card: path's icon kind (FM_ASSOC_*) and, for a
// project, its default tool in tool (max bytes; "" otherwise). Never brings
// up a DOS requester (a missing icon.library just gives FM_ASSOC_NOLIB).
int fm_assoc_info(const char *path, char *tool, int max);

// Quote s into out if it contains a space; returns out.
char *fm_assoc_quote(const char *s, char *out, int max);

// Close icon.library (at exit).
void fm_assoc_shutdown(void);
