// fm_clip - file clipboard (task 4.4) on the Amiga clipboard.device.
//
// Payload: IFF FORM "FMCB"
//   HEAD  UWORD version (1), UWORD op (FM_CLIP_COPY / FM_CLIP_CUT),
//         ULONG count, ULONG total_bytes
//   PROV  provider name, NUL-terminated
//   SDIR  source directory path, NUL-terminated
//   ENTS  count records: ULONG prot, ULONG size, UBYTE flags (1 = drawer),
//         UBYTE namelen, name bytes, padded to an even length
// The clip is written and read as a stream, so selection size does not
// need a buffer. clipboard.device lives in DEVS: on KS1.3 and keeps clips
// under CLIPS:; when it cannot be used, a small internal buffer stands in
// (fm_clip_internal() tells the UI).
#pragma once

#include <exec/types.h>
#include "fm_provider.h"

#define FM_CLIP_COPY 0
#define FM_CLIP_CUT  1

struct fm_clip_head {
	UWORD op;
	ULONG count;
	ULONG bytes;
	char provider[16];
	char dir[FM_MAX_PATH];
};

struct fm_clip_entry {
	ULONG prot;
	ULONG size;
	UBYTE is_dir;
	char name[FM_MAX_NAME];
};

// Writing: begin with the header (count/bytes known) and the total size of
// the entry records (sum of fm_clip_record_size over the names: IFF needs
// the FORM length up front), add exactly head->count entries, then end.
// Returns 0 or FM_ERR_*.
int fm_clip_write_begin(const struct fm_clip_head *head, ULONG records);
ULONG fm_clip_record_size(const char *name);
int fm_clip_write_entry(const struct fm_clip_entry *e);
int fm_clip_write_end(void);

// Reading: begin fills head (FM_ERR_NOTFOUND if the clip holds no files,
// e.g. text from another program); then read head->count entries; end
// releases the clip. Returns 0 or FM_ERR_*.
int fm_clip_read_begin(struct fm_clip_head *head);
int fm_clip_read_entry(struct fm_clip_entry *e);
void fm_clip_read_end(void);

// Replace the clip with an empty file list (after a cut has been pasted).
void fm_clip_clear(void);

// 1 if the last operation used the internal fallback buffer.
int fm_clip_internal(void);

// Close clipboard.device (at exit).
void fm_clip_shutdown(void);
