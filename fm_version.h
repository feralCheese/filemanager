// fm_version - the program's name and version, shown by Help > About and
// by the AmigaDOS Version command (the $VER string in main.c).
// Bump FM_VERSION and FM_DATE (dd.mm.yyyy) for each release.
#pragma once

#define FM_NAME    "File Manager"
#define FM_VERSION "1.0"
#define FM_DATE    "22.12.2026"

// The CPU this build is compiled for (task 7.2: three builds).
#if defined(__mc68060__) || defined(__mc68040__)
#define FM_BUILD "68040/68060"
#elif defined(__mc68020__) || defined(__mc68030__)
#define FM_BUILD "68020/68030"
#else
#define FM_BUILD "68000 (any Amiga)"
#endif
