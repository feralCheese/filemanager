// fm_provider - filesystem provider abstraction (design D3/D4).
//
// All browsing and file operations go through this interface; the UI never
// contains provider-specific branches. The header (and everything built on
// it) MUST stay free of AmigaDOS- and ZIP-specific members so a future LHA
// provider can slot in unchanged (tasks.md LHA-contract requirement).
//
// Conventions:
//   - A location is a NUL-terminated path string understood by exactly one
//     provider, e.g. "DF0:Work" (amigados) or "DF0:Games.zip/level1.bin"
//     (zip). Providers own the parsing of their prefixes.
//   - Listing is always streamed (readdir one entry at a time); no provider
//     caches a whole directory (design D5 / 512K budget).
//   - Return convention: 0 = success, negative = -FM_ERR_*.

#pragma once

#include <exec/types.h>

#define FM_MAX_PATH 128
#define FM_MAX_NAME 32 // display name; full name lives in the path
#define FM_MAX_DEV 8   // device name of a root ("DF0"), see roots()

// --- Amiga protection bits: the PRIMARY attribute vocabulary (design D4).
// Bit positions match AmigaDOS fib_Protection (FIBB_*); h (hidden) is bit 7,
// the eighth column of the KS1.3 List command ("hsparwed").
// Logic is POSITIVE for every bit: set = the flag/permission is present (the
// letter shows in "hsparwed"). AmigaDOS stores r/w/e/d inverted (set =
// denied), so the AmigaDOS provider flips bits 0-3 on the way in and out;
// other providers never see that quirk.
#define FM_PROT_DELETE  (1L << 0) // d
#define FM_PROT_EXECUTE (1L << 1) // e
#define FM_PROT_WRITE   (1L << 2) // w
#define FM_PROT_READ    (1L << 3) // r
#define FM_PROT_ARCHIVE (1L << 4) // a
#define FM_PROT_PURE    (1L << 5) // p
#define FM_PROT_SCRIPT  (1L << 6) // s
#define FM_PROT_HIDDEN  (1L << 7)  // h
// Everything a user may edit in the attribute dialog; round-trips losslessly
// for AmigaDOS entries.
#define FM_PROT_ALL (FM_PROT_DELETE | FM_PROT_EXECUTE | FM_PROT_WRITE | \
                     FM_PROT_READ | FM_PROT_ARCHIVE | FM_PROT_PURE | \
                     FM_PROT_SCRIPT | FM_PROT_HIDDEN)

// --- Attribute support: what a provider can show/edit (spec: attribute
// dialogs filter by this mask).
#define FM_ATTR_SIZE   (1L << 0)
#define FM_ATTR_DATE   (1L << 1)
#define FM_ATTR_PROT   (1L << 2) // protection bits present
#define FM_ATTR_PROTSET (1L << 3) // protection bits editable
#define FM_ATTR_WRITE  (1L << 4) // write/open supported (drag & drop target)
// Locations are real system paths: other programs, a CLI and icon.library
// can use them directly (run a program, CLI Here, .info lookup). Archive
// contents are not.
#define FM_ATTR_NATIVE (1L << 5)

// --- Entry kinds.
#define FM_TYPE_DIR  1
#define FM_TYPE_FILE 2

// --- Errors.
enum fm_err {
	FM_ERR_IO = -1,
	FM_ERR_NOTFOUND = -2,
	FM_ERR_EXISTS = -3,
	FM_ERR_PROT = -4,    // protection bit conflict (e.g. delete with d unset)
	FM_ERR_NOMEM = -5,
	FM_ERR_NOTSUP = -6,
	FM_ERR_BADARCHIVE = -7,
	FM_ERR_CANCEL = -8,   // progress hook asked to stop
	FM_ERR_XDEV = -9,     // rename across volumes/providers: copy+delete
	FM_ERR_NOTEMPTY = -10, // directory not empty
	FM_ERR_FULL = -11,    // destination full
	FM_ERR_INUSE = -12,   // object in use (e.g. a drawer held by an assign)
};

struct fm_provider; // opaque; registered implementations (amigados, zip, ...)

// Common entry: native protection bits + size + date, per the spec.
struct fm_entry {
	UBYTE  name[FM_MAX_NAME]; // display name, NUL-terminated
	ULONG  type;              // FM_TYPE_DIR / FM_TYPE_FILE
	ULONG  prot;              // FM_PROT_* (providers fill what they support)
	ULONG  size;              // bytes (FM_ATTR_SIZE)
	ULONG  disk_size;         // bytes it occupies where it is stored (on
	                          // the volume, or packed in an archive);
	                          // 0 = unknown
	UWORD  year;              // full year, e.g. 1988 (FM_ATTR_DATE)
	UBYTE  month;             // 1-12
	UBYTE  day;               // 1-31
	UBYTE  hour;              // 0-23
	UBYTE  minute;            // 0-59
	UBYTE  is_dir;            // convenience mirror of type == FM_TYPE_DIR
};

// Open file/stream handle (opaque to callers).
struct fm_file;

// File access modes for open().
#define FM_OPEN_READ  1
#define FM_OPEN_WRITE 2

// Provider operation table. Every function is mandatory except where a
// comment says a provider may return -FM_ERR_NOTSUP.
struct fm_provider_ops {
	const char *name;       // "amigados", "zip", "lha", ...
	ULONG       attributes; // FM_ATTR_* this provider supports
	ULONG       prot_bits;  // FM_PROT_* bits it stores: the attribute
	                        // editor offers only these (spec)
	// Archive providers that create archives: the file name extension
	// that makes copying into "<name><ext>/" create one (".zip"). NULL if
	// the provider creates none.
	const char *archive_ext;

	// How strongly this provider claims path: 0 = not at all, higher wins.
	// NULL = default provider, used when nothing else claims the path.
	int (*claims)(const char *path);
	// FM_ERR_* explaining the last NULL from opendir()/open().
	int (*error)(void);

	// Stream the entries of a directory-like location (volume root, folder,
	// or archive). Returns the handle or NULL.
	struct fm_file *(*opendir)(const char *path);
	// Next entry; fills *e. 1 = got one, 0 = end of listing, <0 = error.
	LONG (*readdir)(struct fm_file *d, struct fm_entry *e);
	int (*closedir)(struct fm_file *d);

	// Stat a single location.
	int (*stat)(const char *path, struct fm_entry *e);

	// Byte-level file access (streaming; bounded buffers, design D5).
	struct fm_file *(*open)(const char *path, ULONG mode);
	LONG (*read)(struct fm_file *f, void *buf, ULONG len);
	LONG (*write)(struct fm_file *f, const void *buf, ULONG len);
	int (*close)(struct fm_file *f);
	// Optional (may be NULL): move f's position to pos bytes from the
	// start. Returns 0 or FM_ERR_*. Archive providers need it to reach a
	// directory kept at the end of the archive file.
	int (*seek)(struct fm_file *f, ULONG pos);

	// Name-level operations. unlink() enforces FM_PROT_DELETE (returns
	// FM_ERR_PROT) unless force is set; directories must be empty.
	// rename() returns FM_ERR_XDEV when the target is on another volume.
	// set_prot(): new = (old & ~(clear & mask)) | (set & mask), restricted
	// to the bits the provider supports.
	// open() enforces FM_PROT_READ / FM_PROT_WRITE (an existing file is
	// replaced on FM_OPEN_WRITE).
	int (*unlink)(const char *path, int force);
	int (*rename)(const char *oldpath, const char *newpath);
	int (*mkdir)(const char *path);
	int (*set_prot)(const char *path, ULONG mask, ULONG setbits, ULONG clearbits);

	// Optional (may be NULL): free and total space, in KB, of the volume
	// holding path - for the status bar. Returns 0 or FM_ERR_*.
	int (*volinfo)(const char *path, ULONG *free_kb, ULONG *total_kb);

	// Optional (may be NULL): finish writes made under the location path
	// (a batch of copies into it is complete). Archive providers write
	// their index here; until then a new archive is incomplete. Callers
	// flush the destination after every batch, also after an error or
	// cancel. Returns 0 or FM_ERR_*.
	int (*flush)(const char *path);

	// Optional (may be NULL): the provider's top-level locations, the
	// children of the "Computer" root. name[i] is the root's name; its
	// location is "<name>:" (the Amiga path namespace). dev[i] is the
	// drive or device serving it ("DF0"), or "". Returns the count or
	// FM_ERR_*.
	int (*roots)(char name[][FM_MAX_NAME], char dev[][FM_MAX_DEV], int max);

	// Optional (may be NULL): what kind of drive dev (a roots() dev[]
	// entry, "DF0") is - FM_DRIVE_* - from what the drive reports, not
	// its name; no disk is read (change drive-icons).
	int (*drive_kind)(const char *dev);

	// Optional (may be NULL): in, a full location as typed ("SYS:Prefs",
	// "DF0:", "Work:a.lha/sub"), as the path the browser uses (volume
	// name, "Workbench:Prefs"): drive and assign names become the volume
	// path; a part past what exists (inside an archive) is kept as typed.
	// Quiet (no requesters). Returns 0 or FM_ERR_NOTFOUND (change
	// address-toolbar).
	int (*canonical)(const char *in, char *out);
};

// Drive kinds for volume icons (change drive-icons). Unknown drives are
// FM_DRIVE_HD.
enum fm_drive_kind {
	FM_DRIVE_HD, FM_DRIVE_FLOPPY, FM_DRIVE_RAM, FM_DRIVE_CD, FM_DRIVE_NET
};

// --- Registry: locations are routed to providers by their claims() score;
// the provider registered with claims == NULL takes everything else.
// Registered once at startup into a fixed table (FM_MAX_PROVIDERS).
#define FM_MAX_PROVIDERS 4
void fm_provider_register(const struct fm_provider_ops *ops);
// Returns the provider with the highest claims() score, else the default.
const struct fm_provider_ops *fm_provider_for_path(const char *path);
// Iterate all registered providers (index 0..n-1); returns count.
int fm_provider_list(const struct fm_provider_ops **out, int max);

// Locations inside a file: an archive's contents are named "<file>/..."
// ("DF0:Games.zip/" is the archive root, "DF0:Games.zip" the file itself).
// 1 if some provider other than the one holding the file browses path/
// as a directory-like location. The UI uses this to treat such files like
// drawers without knowing any format.
int fm_provider_browsable(const char *path);

// The kind of drive dev is (FM_DRIVE_*), from the first provider that
// knows; FM_DRIVE_HD when none does.
int fm_provider_drive_kind(const char *dev);

// A typed location as the browser's path (see canonical()), by the first
// provider that offers it. Returns 0 or FM_ERR_NOTFOUND.
int fm_provider_canonical(const char *in, char *out);

// All providers' roots (see roots()), in registration order; returns the
// count (at most max).
int fm_provider_roots(char name[][FM_MAX_NAME], char dev[][FM_MAX_DEV],
		      int max);

// The k-th registered provider (k = 0, 1, ...) that creates archives
// (archive_ext set), or NULL past the last: the UI offers one create
// command per such provider, named after it.
const struct fm_provider_ops *fm_provider_archiver(int k);