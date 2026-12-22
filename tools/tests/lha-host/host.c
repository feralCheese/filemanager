// Host harness for fm_lha: the real provider (fm_lha.c + codecs) on the PC,
// reading and writing ordinary files through a host-file provider that
// stands in for AmigaDOS. Paths: "W:<path relative to the current dir>".
//
//   lhahost list ARCH                 entries, recursively
//   lhahost extract ARCH OUTDIR [N]   every file (reads of N bytes, default
//                                     4096: fm_ops' copy buffer)
//   lhahost test ARCH                 read everything, report damage
//   lhahost pack ARCH SRC...          create ARCH from files/drawers (prot
//                                     set from a name hash, printed)
//   lhahost packcut ARCH SRC...       as pack, but the last file is cut off
//                                     again (cancel) before the next one
//
// Built by build.sh. Exit status 0 = everything succeeded.
#include <ctype.h>
#include <dirent.h>
#include <direct.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "fm_provider.h"
#include "fm_lha.h"
#include "fm_sys.h"

// ---- stubs for the Amiga side -------------------------------------------------

int fm_lower(int c) {
	return tolower(c);
}

void fm_sys_now(struct fm_entry *e) {
	e->year = 2026;
	e->month = 12;
	e->day = 22;
	e->hour = 12;
	e->minute = 34;
}

static long mem_live;

void *fm_mem_alloc(ULONG size) {
	void *p = malloc(size);
	if (p)
		mem_live += (long)size;
	return p;
}

void fm_mem_free(void *p, ULONG size) {
	if (p) {
		free(p);
		mem_live -= (long)size;
	}
}

// ---- host-file provider ---------------------------------------------------------

static int host_path(const char *path, char *out) {
	if (strncmp(path, "W:", 2))
		return 0;
	snprintf(out, 1024, "%s", path[2] ? path + 2 : ".");
	return 1;
}

struct hfile {
	FILE *f;
	DIR *d;
	char dir[1024];
};

static int herr;

static int host_error(void) {
	return herr;
}

static int host_stat(const char *path, struct fm_entry *e) {
	char p[1024];
	struct stat st;
	const char *nm;

	if (!host_path(path, p) || stat(p, &st))
		return herr = FM_ERR_NOTFOUND;
	memset(e, 0, sizeof(*e));
	nm = strrchr(path, '/');
	nm = nm ? nm + 1 : path + 2;
	snprintf((char *)e->name, FM_MAX_NAME, "%s", nm);
	e->is_dir = S_ISDIR(st.st_mode) ? 1 : 0;
	e->type = e->is_dir ? FM_TYPE_DIR : FM_TYPE_FILE;
	e->size = e->is_dir ? 0 : (ULONG)st.st_size;
	e->prot = FM_PROT_READ | FM_PROT_WRITE | FM_PROT_EXECUTE
		  | FM_PROT_DELETE;
	return 0;
}

static struct fm_file *host_open(const char *path, ULONG mode) {
	char p[1024];
	struct hfile *h;
	FILE *f;

	if (!host_path(path, p)) {
		herr = FM_ERR_NOTFOUND;
		return 0;
	}
	f = fopen(p, mode == FM_OPEN_READ ? "rb" : "w+b");
	if (!f) {
		herr = mode == FM_OPEN_READ ? FM_ERR_NOTFOUND : FM_ERR_IO;
		return 0;
	}
	h = calloc(1, sizeof(*h));
	h->f = f;
	return (struct fm_file *)h;
}

static LONG host_read(struct fm_file *f, void *buf, ULONG len) {
	struct hfile *h = (struct hfile *)f;
	fseek(h->f, 0, SEEK_CUR); // C stdio: a seek between write and read
	return (LONG)fread(buf, 1, len, h->f);
}

static LONG host_write(struct fm_file *f, const void *buf, ULONG len) {
	struct hfile *h = (struct hfile *)f;
	fseek(h->f, 0, SEEK_CUR);
	return fwrite(buf, 1, len, h->f) == len ? (LONG)len : FM_ERR_IO;
}

static int host_seek(struct fm_file *f, ULONG pos) {
	struct hfile *h = (struct hfile *)f;
	return fseek(h->f, (long)pos, SEEK_SET) ? FM_ERR_IO : 0;
}

static int host_close(struct fm_file *f) {
	struct hfile *h = (struct hfile *)f;
	if (h->f)
		fclose(h->f);
	free(h);
	return 0;
}

static struct fm_file *host_opendir(const char *path) {
	char p[1024];
	struct hfile *h;
	DIR *d;

	if (!host_path(path, p) || !(d = opendir(p))) {
		herr = FM_ERR_NOTFOUND;
		return 0;
	}
	h = calloc(1, sizeof(*h));
	h->d = d;
	snprintf(h->dir, sizeof(h->dir), "%s", path);
	return (struct fm_file *)h;
}

static LONG host_readdir(struct fm_file *f, struct fm_entry *e) {
	struct hfile *h = (struct hfile *)f;
	struct dirent *de;
	char full[1100];

	while ((de = readdir(h->d))) {
		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
			continue;
		snprintf(full, sizeof(full), "%s%s%s", h->dir,
			 h->dir[strlen(h->dir) - 1] == ':' ? "" : "/",
			 de->d_name);
		if (host_stat(full, e) == 0)
			return 1;
	}
	return 0;
}

static int host_closedir(struct fm_file *f) {
	struct hfile *h = (struct hfile *)f;
	closedir(h->d);
	free(h);
	return 0;
}

static int host_unlink(const char *path, int force) {
	char p[1024];
	(void)force;
	if (!host_path(path, p) || remove(p))
		return FM_ERR_NOTFOUND;
	return 0;
}

static int host_rename(const char *a, const char *b) {
	(void)a;
	(void)b;
	return FM_ERR_NOTSUP;
}

static int host_mkdir(const char *path) {
	char p[1024];
	if (!host_path(path, p))
		return FM_ERR_NOTFOUND;
	if (_mkdir(p))
		return errno == EEXIST ? FM_ERR_EXISTS : FM_ERR_IO;
	return 0;
}

static int host_set_prot(const char *path, ULONG m, ULONG s, ULONG c) {
	(void)path;
	(void)m;
	(void)s;
	(void)c;
	return 0;
}

static const struct fm_provider_ops host_ops = {
	.name = "host",
	.attributes = FM_ATTR_SIZE | FM_ATTR_WRITE | FM_ATTR_NATIVE,
	.prot_bits = FM_PROT_ALL,
	.claims = 0,
	.error = host_error,
	.opendir = host_opendir,
	.readdir = host_readdir,
	.closedir = host_closedir,
	.stat = host_stat,
	.open = host_open,
	.read = host_read,
	.write = host_write,
	.close = host_close,
	.seek = host_seek,
	.unlink = host_unlink,
	.rename = host_rename,
	.mkdir = host_mkdir,
	.set_prot = host_set_prot,
};

// ---- driver ---------------------------------------------------------------------

static const char *errname(int e) {
	switch (e) {
	case FM_ERR_IO: return "IO";
	case FM_ERR_NOTFOUND: return "NOTFOUND";
	case FM_ERR_EXISTS: return "EXISTS";
	case FM_ERR_NOMEM: return "NOMEM";
	case FM_ERR_NOTSUP: return "NOTSUP";
	case FM_ERR_BADARCHIVE: return "BADARCHIVE";
	case FM_ERR_INUSE: return "INUSE";
	}
	return "?";
}

static void prot_str(ULONG p, char *b) {
	static const char l[] = "hsparwed";
	int i;
	for (i = 0; i < 8; i++)
		b[i] = (p & (1UL << (7 - i))) ? l[i] : '-';
	b[8] = 0;
}

static int failures;
static ULONG chunk = 4096;
static const char *outdir;

static int extract_file(const char *loc, const char *rel) {
	const struct fm_provider_ops *p = fm_provider_for_path(loc);
	static UBYTE buf[65536];
	struct fm_file *f = p->open(loc, FM_OPEN_READ);
	FILE *o = 0;
	LONG n;
	unsigned long total = 0;
	char hp[1100];

	if (!f) {
		printf("  OPENFAIL %s %s\n", rel, errname(p->error()));
		failures++;
		return 0;
	}
	if (outdir) {
		snprintf(hp, sizeof(hp), "%s/%s", outdir, rel);
		o = fopen(hp, "wb");
	}
	while ((n = p->read(f, buf, chunk)) > 0) {
		if (o)
			fwrite(buf, 1, (size_t)n, o);
		total += (unsigned long)n;
	}
	p->close(f);
	if (o)
		fclose(o);
	if (n < 0) {
		printf("  READFAIL %s %s after %lu\n", rel, errname((int)n),
		       total);
		failures++;
		if (outdir)
			remove(hp);
	}
	return 0;
}

// Walk loc (a location inside the archive), rel = path below the root.
static void walk(const char *loc, const char *rel, int mode) {
	const struct fm_provider_ops *p = fm_provider_for_path(loc);
	struct fm_file *d = p->opendir(loc);
	struct fm_entry e;
	LONG r;

	if (!d) {
		printf("OPENDIR %s failed: %s\n", loc, errname(p->error()));
		failures++;
		return;
	}
	while ((r = p->readdir(d, &e)) > 0) {
		char sub[FM_MAX_PATH * 2], subrel[FM_MAX_PATH * 2], pr[9];
		snprintf(sub, sizeof(sub), "%s%s%s", loc,
			 loc[strlen(loc) - 1] == '/' ? "" : "/", e.name);
		snprintf(subrel, sizeof(subrel), "%s%s%s", rel, *rel ? "/" : "",
			 e.name);
		prot_str(e.prot, pr);
		if (mode == 0)
			printf("%s%s %lu %lu %s %04u-%02u-%02u %02u:%02u\n", subrel,
			       e.is_dir ? "/" : "", (unsigned long)e.size,
			       (unsigned long)e.disk_size, pr, e.year, e.month,
			       e.day, e.hour, e.minute);
		if (e.is_dir) {
			if (outdir) {
				char hp[1100];
				snprintf(hp, sizeof(hp), "%s/%s", outdir, subrel);
				_mkdir(hp);
			}
			walk(sub, subrel, mode);
		} else if (mode) {
			extract_file(sub, subrel);
		}
	}
	if (r < 0) {
		printf("READDIR %s failed: %s\n", loc, errname((int)r));
		failures++;
	}
	p->closedir(d);
}

static ULONG prot_for(const char *name) {
	ULONG h = 5381;
	while (*name)
		h = h * 33 + (UBYTE)*name++;
	// Always readable, some variety in the rest.
	return (h & FM_PROT_ALL) | FM_PROT_READ;
}

static int cut_last;

static int pack_one(const char *arch, const char *src, const char *rel) {
	struct stat st;
	char loc[FM_MAX_PATH * 2];

	snprintf(loc, sizeof(loc), "%s/%s", arch, rel);
	if (stat(src, &st))
		return printf("no %s\n", src), failures++, 0;
	if (S_ISDIR(st.st_mode)) {
		DIR *d;
		struct dirent *de;
		int r = fm_lha_ops.mkdir(loc);
		if (r) {
			printf("MKDIR %s %s\n", rel, errname(r));
			failures++;
		}
		d = opendir(src);
		while ((de = readdir(d))) {
			char s2[1024], r2[1024];
			if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
				continue;
			snprintf(s2, sizeof(s2), "%s/%s", src, de->d_name);
			snprintf(r2, sizeof(r2), "%s/%s", rel, de->d_name);
			pack_one(arch, s2, r2);
		}
		closedir(d);
	} else {
		static UBYTE buf[70000];
		FILE *in = fopen(src, "rb");
		struct fm_file *f = fm_lha_ops.open(loc, FM_OPEN_WRITE);
		size_t n, k = 1;
		ULONG prot = prot_for(rel);
		char pr[9];
		int r;

		if (!f) {
			printf("OPENW %s %s\n", rel, errname(fm_lha_ops.error()));
			failures++;
			fclose(in);
			return 0;
		}
		// Varying write sizes, like a copy of mixed buffer fills.
		while ((n = fread(buf, 1, k, in)) > 0) {
			if (fm_lha_ops.write(f, buf, (ULONG)n) != (LONG)n) {
				printf("WRITE %s failed\n", rel);
				failures++;
				break;
			}
			k = k * 7 % 9001 + 1;
		}
		fclose(in);
		r = fm_lha_ops.close(f);
		if (r) {
			printf("CLOSE %s %s\n", rel, errname(r));
			failures++;
		}
		r = fm_lha_ops.set_prot(loc, FM_PROT_ALL, prot, ~prot);
		prot_str(prot, pr);
		printf("packed %s %s%s%s\n", rel, pr, r ? " SETPROT FAILED " : "", r ? errname(r) : "");
		if (cut_last) {
			// A cancelled copy: the partial entry is removed and the
			// next entry overwrites it.
			r = fm_lha_ops.unlink(loc, 1);
			printf("cut %s %s\n", rel, r ? errname(r) : "ok");
		}
	}
	return 0;
}

int main(int argc, char **argv) {
	char loc[FM_MAX_PATH * 2];

	fm_provider_register(&host_ops);
	fm_provider_register(&fm_lha_ops);
	if (argc < 3) {
		fprintf(stderr, "usage: see host.c\n");
		return 2;
	}
	snprintf(loc, sizeof(loc), "W:%s/", argv[2]);
	if (!strcmp(argv[1], "list")) {
		walk(loc, "", 0);
	} else if (!strcmp(argv[1], "extract") && argc >= 4) {
		outdir = argv[3];
		if (argc >= 5)
			chunk = (ULONG)atol(argv[4]);
		walk(loc, "", 1);
	} else if (!strcmp(argv[1], "test")) {
		walk(loc, "", 1);
	} else if (!strncmp(argv[1], "pack", 4) && argc >= 4) {
		char arch[FM_MAX_PATH * 2];
		int i, r;
		cut_last = !strcmp(argv[1], "packcut");
		snprintf(arch, sizeof(arch), "W:%s", argv[2]);
		r = fm_lha_ops.mkdir(loc); // the archive itself
		if (r) {
			printf("create %s: %s\n", arch, errname(r));
			return 1;
		}
		for (i = 3; i < argc; i++) {
			const char *base = strrchr(argv[i], '/');
			pack_one(arch, argv[i], base ? base + 1 : argv[i]);
		}
		r = fm_lha_ops.flush(loc);
		if (r) {
			printf("flush %s\n", errname(r));
			failures++;
		}
	} else {
		fprintf(stderr, "bad command\n");
		return 2;
	}
	if (mem_live) {
		printf("LEAK: %ld bytes of decoder/encoder memory\n", mem_live);
		failures++;
	}
	printf(failures ? "FAILURES: %d\n" : "ok\n", failures);
	return failures ? 1 : 0;
}
