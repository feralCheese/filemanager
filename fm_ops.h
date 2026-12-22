// fm_ops - provider-neutral file operations (task 2.3): copy, move, delete,
// rename, create-directory, with protection-bit checks and progress hooks.
// Everything goes through fm_provider_for_path(), so the same code works on
// any provider (AmigaDOS now, ZIP/LHA later) and across providers.
#pragma once

#include "fm_provider.h"

// Progress hook state, owned by the caller (the progress dialog in 4.1).
// The ops layer fills op/item/bytes and bumps items_done; items_total is
// the caller's own estimate (0 = unknown).
struct fm_progress {
	const char *op;    // "Copy", "Move", "Delete"
	const char *item;  // path of the current item (valid during update)
	ULONG bytes_done;  // of the current item
	ULONG bytes_total;
	ULONG bytes_all;   // bytes copied in the whole operation so far
	ULONG items_done;  // items completed so far
	ULONG items_total; // caller's estimate, 0 = unknown
	UBYTE no_items;    // set by fm_op_move: its delete half counts nothing
	// Called at the start of each item, after every buffer, and when an
	// item completes. Return nonzero to cancel: the operation stops, the
	// partially written file is removed, completed items stay (spec).
	int (*update)(struct fm_progress *p);
	void *user;
};

// Bytes moved per read/write step; carved once from FM_POOL_SCRATCH.
#define FM_OPS_BUFSIZE 4096

// Call once after fm_pool_init(). Returns 1 on success.
int fm_ops_init(void);

// Copy a file or a whole directory tree to dst (the full new path, not
// the destination directory). Protection bits are preserved. Fails with
// FM_ERR_EXISTS rather than overwrite. pr may be NULL.
int fm_op_copy(const char *src, const char *dst, struct fm_progress *pr);

// Move: rename when source and destination share a volume, otherwise copy
// then delete the source. A source whose d bit is clear is refused up
// front (FM_ERR_PROT) so nothing is copied.
int fm_op_move(const char *src, const char *dst, struct fm_progress *pr);

// Delete a file or a directory tree. Entries whose d bit is clear stop the
// operation with FM_ERR_PROT unless force is set.
int fm_op_delete(const char *path, int force, struct fm_progress *pr);

// Totals of a drawer's contents for the Properties card, walked a few
// entries per step (the card stays responsive and can stop it). Archives
// inside count as files. Nesting deeper than FM_TALLY_DEPTH levels is not
// walked (partial = 1).
#define FM_TALLY_DEPTH 6
struct fm_tally {
	ULONG files, dirs; // everything below the drawer
	ULONG bytes;       // sum of file sizes
	ULONG disk;        // sum of sizes on disk (files and drawers)
	UBYTE partial;     // some levels/drawers could not be read
};
// Start at the drawer path: 0 or FM_ERR_*.
int fm_tally_begin(const char *path);
// Count up to a few entries into t: 1 = more to do, 0 = finished.
int fm_tally_step(struct fm_tally *t);
// Close what is still open (finished or not).
void fm_tally_end(void);

// Finish writes into the location dest_dir after a batch of copies (also
// after an error or cancel): archive providers complete the archive here.
int fm_op_flush(const char *dest_dir);

// Integrity test: read every file under the location path (an archive's
// contents, "X.zip/") to its end, so the provider's checks (ZIP: CRC-32
// and size of each entry) run. *files counts the files read. Returns 0,
// or the first FM_ERR_* with fm_op_failed_item() naming the entry.
int fm_op_test(const char *path, ULONG *files, struct fm_progress *pr);

int fm_op_rename(const char *oldpath, const char *newpath);
int fm_op_mkdir(const char *path);

// Path of the item the last failing operation stopped at ("" if none).
const char *fm_op_failed_item(void);

// Join dir and name into out (FM_MAX_PATH bytes), adding '/' unless dir
// ends in ':' or '/'. Returns 0, or FM_ERR_NOMEM when too long.
int fm_path_join(char *out, const char *dir, const char *name);

// 1 if two paths name the same location (AmigaDOS names ignore case).
int fm_path_same(const char *a, const char *b);

// Protection bits as the 8 KS1.3 List columns "hsparwed" (letter = set,
// '-' = clear); out needs 9 bytes.
void fm_prot_string(ULONG prot, char *out);

// Short user-facing text for an FM_ERR_* code ("in use", "disk full", ...).
const char *fm_err_text(int err);
