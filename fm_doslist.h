// fm_doslist - AmigaDOS volume/device enumeration from DosList (task 2.1).
//
// Kickstart 1.3 has no LockDosList() (2.04+); the head is reached the
// documented 1.3 way, DOSBase->dl_Root->rn_Info->di_DevInfo, walked under
// Forbid(). The head is cached after the first lookup.
#pragma once

#include "fm_provider.h"

// Kinds the AmigaDOS provider presents as tree roots.
#define FM_DOSL_DEVICE  DLT_DEVICE  // handler/device node (0)
#define FM_DOSL_ASSIGN  DLT_DIRECTORY // assign (1)
#define FM_DOSL_VOLUME  DLT_VOLUME  // volume node (2)

// Locate the DosList head (call under Forbid, before every walk: the head
// changes as disks come and go). Returns 1 on success, 0 if absent.
int fm_doslist_find(void);

// Byte address of the head node found last, 0 when not found (debug aid).
LONG fm_doslist_head_offset(void);

// Enumerate device/assign/volume nodes. Fills kind[] and path[] (the node
// name with ':' appended, e.g. "DF0:") for up to max entries; returns the
// count, or a negative FM_ERR_* on failure. Duplicate names are listed
// once. Volumes (e.g. "Workbench1.3:") are separate entries from the
// devices ("DF0:") that hold them.
int fm_doslist_enumerate(UBYTE kind[], char path[][FM_MAX_PATH], int max);

// Enumerate and print the volume list to the console (Write(Output()));
// no-op without a console. Used for task verification (task 2.1).
void fm_doslist_report_console(void);

// Device-name buffer size for fm_doslist_volumes ("DF0", "DH0", ...).
#define FM_DEV_NAME FM_MAX_DEV

// Mounted volumes (disk inserted), the treeview's children of the computer
// root: name[i] is the volume name without ':' ("Workbench1.3"), dev[i] the
// drive serving it without ':' ("DF1"), or "" if none matches. Returns the
// count, or a negative FM_ERR_* on failure.
int fm_doslist_volumes(char name[][FM_MAX_NAME], char dev[][FM_DEV_NAME],
		       int max);

// What kind of drive dev ("DF0", "DH0", no ':') is, FM_DRIVE_*, from its
// device node: the device driver and DosType in its startup message, its
// handler's name, and only last its name. Reads no disk; unknown drives
// are FM_DRIVE_HD (change drive-icons).
int fm_doslist_drive_kind(const char *dev);

// Test builds (FM_REPORT): one line per device node with what it reports
// (device, unit, DosType, handler) and the kind chosen.
void fm_doslist_report_drives(void);
