// fm_amigados - AmigaDOS provider (design D3): volumes via fm_doslist,
// directories streamed with Lock/Examine/ExNext, files via Open/Read/Write
// (1.3-era APIs only).
#pragma once

#include "fm_provider.h"

// Maximum directories open at once (nested walks, e.g. recursive search).
// Handles come from a fixed table: no AllocMem per listing (design D5).
#define FM_ADOS_MAX_DIRS 6
// Maximum files open at once (a copy needs two; an archive being listed or
// read through another provider holds one each).
#define FM_ADOS_MAX_FILES 6

extern const struct fm_provider_ops fm_amigados_ops;

// Direct entry points (also reachable through fm_amigados_ops).
struct fm_file *fm_ados_opendir(const char *path);
LONG fm_ados_readdir(struct fm_file *d, struct fm_entry *e);
int fm_ados_closedir(struct fm_file *d);
int fm_ados_stat(const char *path, struct fm_entry *e);
struct fm_file *fm_ados_open(const char *path, ULONG mode);
LONG fm_ados_read(struct fm_file *f, void *buf, ULONG len);
LONG fm_ados_write(struct fm_file *f, const void *buf, ULONG len);
int fm_ados_close(struct fm_file *f);
int fm_ados_seek(struct fm_file *f, ULONG pos);
int fm_ados_unlink(const char *path, int force);
int fm_ados_rename(const char *oldpath, const char *newpath);
int fm_ados_mkdir(const char *path);
int fm_ados_set_prot(const char *path, ULONG mask, ULONG setbits,
		     ULONG clearbits);

int fm_ados_volinfo(const char *path, ULONG *free_kb, ULONG *total_kb);

// AmigaDOS error code of the last failing call (IoErr), for diagnostics.
LONG fm_ados_last_error(void);
