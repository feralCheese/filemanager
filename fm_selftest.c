// fm_selftest - on-guest verification for provider tasks, printed to the
// CLI so a screenshot can confirm the result (no UI exists yet).
//
// Task 2.2: checks the fixed handle table on DF0:, then builds RAM:big
// (200 files, every combination of the 7 classic protection bits, varied
// sizes), streams it through the AmigaDOS provider
// while printing progress, and checks every entry against the bits that
// were set and against stat(). Then builds RAM:bits (8 distinct patterns)
// and prints it in List-like form for comparison with C:List.
#include "support/gcc8_c_support.h"
#include "fm_selftest.h"
#include "fm_amigados.h"
#include "fm_ops.h"
#include "fm_sys.h"
#include "fm_provider.h"
#include "fm_zip.h"
#include "fm_lha.h"

#include <exec/types.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <dos/dos.h>
#include <inline/dos.h>
#include <inline/exec.h>

extern struct ExecBase *SysBase;

#define BIG_COUNT 200
// 1 = also print RAM:bits List-style (verified against C:List in task 2.2).
#define FM_SELFTEST_BITS_LISTING 0
#define AMIGADOS_DENY_BITS 0x0F // r/w/e/d are stored inverted

static void out(const char *s) {
	BPTR o = Output();
	if (o)
		Write(o, (STRPTR)s, (unsigned long)strlen(s));
}

static void out_num(ULONG v) {
	char b[12];
	int i = 11;
	b[i] = 0;
	do {
		b[--i] = (char)('0' + v % 10);
		v /= 10;
	} while (v && i > 0);
	out(&b[i]);
}

static void out_num_w(ULONG v, int width) {
	ULONG t = v;
	int digits = 1;
	while (t >= 10) {
		t /= 10;
		digits++;
	}
	while (digits++ < width)
		out(" ");
	out_num(v);
}

static void out_2(ULONG v) {
	char b[3] = { (char)('0' + v / 10 % 10), (char)('0' + v % 10), 0 };
	out(b);
}

// "sparwed", positive logic: letter shown = flag present.
static void out_prot(ULONG prot) {
	static const char letters[] = "sparwed";
	char b[8];
	int i;
	for (i = 0; i < 7; i++)
		b[i] = (prot & (1UL << (6 - i))) ? letters[i] : '-';
	b[7] = 0;
	out(b);
}

static void out_date(const struct fm_entry *e) {
	static const char mon[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
	char m[4];
	int k = (e->month - 1) * 3;
	m[0] = mon[k];
	m[1] = mon[k + 1];
	m[2] = mon[k + 2];
	m[3] = 0;
	out_2(e->day);
	out("-");
	out(m);
	out("-");
	out_2(e->year % 100);
	out(" ");
	out_2(e->hour);
	out(":");
	out_2(e->minute);
}

// Builds "<dir>/<prefix><NNN>" into buf.
static void make_name(char *buf, const char *dir, char prefix, int n) {
	int l = 0;
	while (*dir)
		buf[l++] = *dir++;
	buf[l++] = '/';
	buf[l++] = prefix;
	buf[l++] = (char)('0' + n / 100);
	buf[l++] = (char)('0' + n / 10 % 10);
	buf[l++] = (char)('0' + n % 10);
	buf[l] = 0;
}

static int parse_index(const UBYTE *name) {
	if (name[0] != 'f' || name[4] != 0)
		return -1;
	return (name[1] - '0') * 100 + (name[2] - '0') * 10 + (name[3] - '0');
}

// Create a file with `size` bytes and AmigaDOS protection `fibprot`.
static int make_file(const char *path, ULONG size, LONG fibprot) {
	static const char fill[] = "0123456789abcdef";
	BPTR fh = Open((CONST_STRPTR)path, MODE_NEWFILE);
	if (!fh)
		return 0;
	if (size)
		Write(fh, (STRPTR)fill, size);
	Close(fh);
	return SetProtection((CONST_STRPTR)path, fibprot) != 0;
}

// Pattern for file i: all 128 combinations of bits 0-6 (s p a r w e d),
// stored AmigaDOS-style (r/w/e/d set = denied).
static LONG big_fibprot(int i) {
	return (LONG)(i & 0x7F);
}

static ULONG big_size(int i) {
	return (ULONG)(i % 13);
}

static void test_big(void) {
	static UBYTE seen[(BIG_COUNT + 7) / 8];
	char path[40];
	struct fm_entry e, st;
	struct fm_file *d;
	ULONG pool_before[FM_POOL_COUNT];
	ULONG mem_before, mem_after;
	int i, count = 0, prot_bad = 0, size_bad = 0, stat_bad = 0, dup = 0,
	    alien = 0, created = 0;
	LONG r;

	UnLock(CreateDir((CONST_STRPTR)"RAM:big")); // UnLock(0) is a no-op
	for (i = 0; i < BIG_COUNT; i++) {
		make_name(path, "RAM:big", 'f', i);
		created += make_file(path, big_size(i), big_fibprot(i));
	}
	out("task2.2 big: created ");
	out_num((ULONG)created);
	out("\nstream:");

	for (i = 0; i < FM_POOL_COUNT; i++)
		pool_before[i] = fm_pool_used(i);
	memset(seen, 0, sizeof(seen));
	mem_before = AvailMem(MEMF_ANY);

	d = fm_ados_opendir("RAM:big");
	if (!d) {
		out(" opendir failed, IoErr ");
		out_num((ULONG)fm_ados_last_error());
		out("\n");
		return;
	}
	while ((r = fm_ados_readdir(d, &e)) > 0) {
		int idx = parse_index(e.name);
		count++;
		if (count % 25 == 0) { // progressive: printed while streaming
			out(" ");
			out_num((ULONG)count);
		}
		if (idx < 0 || idx >= BIG_COUNT) {
			alien++;
			continue;
		}
		if (seen[idx >> 3] & (1 << (idx & 7)))
			dup++;
		seen[idx >> 3] |= (UBYTE)(1 << (idx & 7));
		if ((e.prot & 0x7F) != ((ULONG)big_fibprot(idx) ^ AMIGADOS_DENY_BITS))
			prot_bad++;
		if (e.size != big_size(idx) || e.is_dir)
			size_bad++;
		make_name(path, "RAM:big", 'f', idx);
		if (fm_ados_stat(path, &st) != 0 || st.prot != e.prot
			|| st.size != e.size)
			stat_bad++;
	}
	fm_ados_closedir(d);
	mem_after = AvailMem(MEMF_ANY);

	out("\ntask2.2 big: ");
	out_num((ULONG)count);
	out(" listed, prot bad=");
	out_num((ULONG)prot_bad);
	out(" size bad=");
	out_num((ULONG)size_bad);
	out(" stat bad=");
	out_num((ULONG)stat_bad);
	out(" dup=");
	out_num((ULONG)dup);
	out(" other=");
	out_num((ULONG)alien);
	out(r < 0 ? " ERR" : "");
	{
		int pool_grew = 0;
		for (i = 0; i < FM_POOL_COUNT; i++)
			if (fm_pool_used(i) != pool_before[i])
				pool_grew = 1;
		out("\ntask2.2 mem: pools ");
		out(pool_grew ? "GREW" : "unchanged");
		out(", free before=");
		out_num(mem_before);
		out(" after=");
		out_num(mem_after);
	}
	out((count == BIG_COUNT && !prot_bad && !size_bad && !stat_bad && !dup
	     && !alien && r == 0) ? "\ntask2.2 big: PASS\n" : "\ntask2.2 big: FAIL\n");
}

// Handle table bound: FM_ADOS_MAX_DIRS opens succeed, the next fails, and
// closing frees the slots again.
static void test_handles(void) {
	struct fm_file *h[FM_ADOS_MAX_DIRS + 1];
	int i, ok = 1;

	for (i = 0; i <= FM_ADOS_MAX_DIRS; i++)
		h[i] = fm_ados_opendir("DF0:");
	for (i = 0; i < FM_ADOS_MAX_DIRS; i++)
		if (!h[i])
			ok = 0;
	if (h[FM_ADOS_MAX_DIRS])
		ok = 0;
	for (i = 0; i <= FM_ADOS_MAX_DIRS; i++)
		if (h[i])
			fm_ados_closedir(h[i]);
	h[0] = fm_ados_opendir("DF0:");
	if (!h[0])
		ok = 0;
	else
		fm_ados_closedir(h[0]);
	if (fm_ados_opendir("DF0:nonexistent"))
		ok = 0;
	out(ok ? "task2.2 handles: PASS\n" : "task2.2 handles: FAIL\n");
}

// Eight distinct patterns for a side-by-side check against C:List.
static void test_bits(void) {
	static const LONG pat[8] = { 0x00, 0x01, 0x0F, 0x10, 0x20, 0x40, 0x05,
				     0x78 };
	char path[40];
	struct fm_entry e;
	struct fm_file *d;
	int i;

	UnLock(CreateDir((CONST_STRPTR)"RAM:bits"));
	for (i = 0; i < 8; i++) {
		make_name(path, "RAM:bits", 'b', i);
		make_file(path, (ULONG)(i * 2), pat[i]);
	}
	out("task2.2 RAM:bits via provider:\n");
	d = fm_ados_opendir("RAM:bits");
	if (!d) {
		out(" opendir failed\n");
		return;
	}
	while (fm_ados_readdir(d, &e) > 0) {
		out(" ");
		out((const char *)e.name);
		out_num_w(e.size, 4);
		out(" ");
		out_prot(e.prot);
		out(" ");
		out_date(&e);
		out("\n");
	}
	fm_ados_closedir(d);
}

// KS1.3 loads the RAM: handler from L:Ram-Handler on first use; the boot
// floppy has none, so RAM: only works once L: points at a disk that does
// (e.g. "assign L: DF1:L").
static int ram_available(const char *who) {
	BPTR ram = Lock((CONST_STRPTR)"RAM:", ACCESS_READ);
	if (!ram) {
		LONG err = IoErr(); // before Write() overwrites it
		out(who);
		out(": RAM: unavailable, IoErr ");
		out_num((ULONG)err);
		out(" (needs L:Ram-Handler)\n");
		return 0;
	}
	UnLock(ram);
	return 1;
}

void fm_selftest_task22(void) {
	if (!DOSBase || !Output())
		return;
	test_handles();
	if (!ram_available("task2.2"))
		return;
	test_big();
#if FM_SELFTEST_BITS_LISTING
	test_bits();
#else
	(void)test_bits;
#endif
}

// ---- task 2.3: file operations ----------------------------------------------

#define T23_SIZE 10000UL // > 2 copy buffers, so a copy takes several steps

static int t23_fails;

static void check(const char *what, int ok, int err) {
	out(ok ? " ok " : " FAIL ");
	out(what);
	if (!ok) {
		out("(");
		if (err < 0) {
			out("-");
			out_num((ULONG)-err);
		} else
			out_num((ULONG)err);
		out(" ");
		out(fm_op_failed_item());
		out(")");
		t23_fails++;
	}
}

static UBYTE pattern(ULONG i, int seed) {
	return (UBYTE)(i * 7 + (ULONG)seed);
}

static const struct fm_provider_ops *P(const char *path) {
	return fm_provider_for_path(path);
}

static int exists(const char *path) {
	struct fm_entry e;
	return P(path)->stat(path, &e) == 0;
}

static ULONG prot_of(const char *path) {
	struct fm_entry e;
	return P(path)->stat(path, &e) == 0 ? e.prot : 0xFFFFFFFFUL;
}

// Write `size` bytes of pattern(seed) through the provider.
static int write_pattern(const char *path, ULONG size, int seed) {
	static UBYTE buf[500];
	struct fm_file *f = P(path)->open(path, FM_OPEN_WRITE);
	ULONG done = 0;

	if (!f)
		return P(path)->error();
	while (done < size) {
		ULONG n = size - done > sizeof(buf) ? sizeof(buf) : size - done, i;
		for (i = 0; i < n; i++)
			buf[i] = pattern(done + i, seed);
		if (P(path)->write(f, buf, n) != (LONG)n) {
			P(path)->close(f);
			return FM_ERR_IO;
		}
		done += n;
	}
	P(path)->close(f);
	return 0;
}

// 1 if the file holds exactly `size` bytes of pattern(seed).
static int verify_pattern(const char *path, ULONG size, int seed) {
	static UBYTE buf[500];
	struct fm_file *f = P(path)->open(path, FM_OPEN_READ);
	ULONG done = 0;
	LONG n;
	int ok = 1;

	if (!f)
		return 0;
	while ((n = P(path)->read(f, buf, sizeof(buf))) > 0) {
		LONG i;
		for (i = 0; i < n; i++)
			if (buf[i] != pattern(done + (ULONG)i, seed))
				ok = 0;
		done += (ULONG)n;
	}
	P(path)->close(f);
	return ok && n == 0 && done == size;
}

static int count_entries(const char *dir) {
	struct fm_entry e;
	struct fm_file *d = P(dir)->opendir(dir);
	int n = 0;
	if (!d)
		return -1;
	while (P(dir)->readdir(d, &e) > 0)
		n++;
	P(dir)->closedir(d);
	return n;
}

struct t23_hook {
	int calls;
	ULONG cancel_after_items; // cancel once this many items are done...
	int cancel;               // ...and the next item is part-way copied
};

static int t23_update(struct fm_progress *p) {
	struct t23_hook *h = (struct t23_hook *)p->user;
	h->calls++;
	// Only mid-file, so the partial-file cleanup path is exercised.
	return h->cancel && p->items_done >= h->cancel_after_items
	       && p->bytes_done > 0 && p->bytes_done < p->bytes_total;
}

static void t23_line(const char *title) {
	out("\nt23 ");
	out(title);
	out(":");
}

void fm_selftest_task23(void) {
	struct fm_progress pr;
	struct t23_hook hook;
	ULONG want;
	int r, i;

	if (!DOSBase || !Output() || !ram_available("task2.3"))
		return;
	if (!fm_ops_init()) {
		out("task2.3: no copy buffer\n");
		return;
	}
	t23_fails = 0;
	fm_op_delete("RAM:t23", 1, 0); // leftovers from an earlier run
	fm_op_delete("DF0:a23", 1, 0);
	fm_op_delete("DF0:e23", 1, 0);

	// mkdir, read/write round trip, protection-checked open.
	t23_line("basic");
	r = fm_op_mkdir("RAM:t23");
	check("mkdir", r == 0, r);
	r = fm_op_mkdir("RAM:t23");
	check("mkdir-exists", r == FM_ERR_EXISTS, r);
	fm_op_mkdir("RAM:t23/sub");
	r = write_pattern("RAM:t23/a", T23_SIZE, 1);
	check("write", r == 0, r);
	check("read", verify_pattern("RAM:t23/a", T23_SIZE, 1), 0);
	write_pattern("RAM:t23/b", 10, 2);
	P("RAM:t23/b")->set_prot("RAM:t23/b", FM_PROT_READ, 0, FM_PROT_READ);
	check("r-bit", !P("RAM:t23/b")->open("RAM:t23/b", FM_OPEN_READ)
	      && P("RAM:t23/b")->error() == FM_ERR_PROT, 0);
	P("RAM:t23/b")->set_prot("RAM:t23/b", FM_PROT_ALL, FM_PROT_READ,
				 FM_PROT_WRITE);
	check("w-bit", !P("RAM:t23/b")->open("RAM:t23/b", FM_OPEN_WRITE)
	      && P("RAM:t23/b")->error() == FM_ERR_PROT, 0);

	// Copy preserves data + every protection bit, reports progress.
	t23_line("copy");
	P("RAM:t23/a")->set_prot("RAM:t23/a", FM_PROT_ALL,
				 FM_PROT_SCRIPT | FM_PROT_ARCHIVE,
				 FM_PROT_EXECUTE);
	want = prot_of("RAM:t23/a");
	memset(&pr, 0, sizeof(pr));
	memset(&hook, 0, sizeof(hook));
	pr.update = t23_update;
	pr.user = &hook;
	r = fm_op_copy("RAM:t23/a", "RAM:t23/sub/a", &pr);
	check("file", r == 0, r);
	check("data", verify_pattern("RAM:t23/sub/a", T23_SIZE, 1), 0);
	check("prot", prot_of("RAM:t23/sub/a") == want, 0);
	check("progress", hook.calls >= 4 && pr.bytes_done == T23_SIZE
	      && pr.items_done == 1, hook.calls);
	r = fm_op_copy("RAM:t23/a", "RAM:t23/sub/a", 0);
	check("no-overwrite", r == FM_ERR_EXISTS, r);
	r = fm_op_copy("RAM:t23/sub", "RAM:t23/sub2", 0);
	check("tree", r == 0 && verify_pattern("RAM:t23/sub2/a", T23_SIZE, 1)
	      && prot_of("RAM:t23/sub2/a") == want, r);
	r = fm_op_copy("RAM:t23/sub", "RAM:t23/sub/x", 0);
	check("into-self", r == FM_ERR_NOTSUP, r);

	// Rename within a volume.
	t23_line("rename");
	r = fm_op_rename("RAM:t23/sub2", "RAM:t23/sub3");
	check("dir", r == 0 && !exists("RAM:t23/sub2")
	      && exists("RAM:t23/sub3/a"), r);

	// Delete honours the d bit (file, and file inside a directory).
	t23_line("delete");
	write_pattern("RAM:t23/c", 10, 3);
	P("RAM:t23/c")->set_prot("RAM:t23/c", FM_PROT_DELETE, 0,
				 FM_PROT_DELETE);
	r = fm_op_delete("RAM:t23/c", 0, 0);
	check("d-bit-blocks", r == FM_ERR_PROT && exists("RAM:t23/c"), r);
	P("RAM:t23/sub3/a")->set_prot("RAM:t23/sub3/a", FM_PROT_DELETE, 0,
				      FM_PROT_DELETE);
	r = fm_op_delete("RAM:t23/sub3", 0, 0);
	check("tree-blocks", r == FM_ERR_PROT && exists("RAM:t23/sub3/a"), r);
	r = fm_op_delete("RAM:t23/sub3", 1, 0);
	check("force", r == 0 && !exists("RAM:t23/sub3"), r);
	r = fm_op_delete("RAM:t23/b", 0, 0);
	check("file", r == 0 && !exists("RAM:t23/b"), r);

	// Cross-volume move RAM: <-> DF0: (copy + delete), and a d-protected
	// source that must not be copied at all.
	t23_line("xvol move");
	r = fm_op_move("RAM:t23/sub/a", "DF0:a23", 0);
	check("to-DF0", r == 0 && !exists("RAM:t23/sub/a")
	      && verify_pattern("DF0:a23", T23_SIZE, 1)
	      && prot_of("DF0:a23") == want, r);
	r = fm_op_move("DF0:a23", "RAM:t23/back", 0);
	check("back", r == 0 && !exists("DF0:a23")
	      && verify_pattern("RAM:t23/back", T23_SIZE, 1)
	      && prot_of("RAM:t23/back") == want, r);
	r = fm_op_move("RAM:t23/c", "DF0:e23", 0);
	check("d-bit-blocks", r == FM_ERR_PROT && exists("RAM:t23/c")
	      && !exists("DF0:e23"), r);

	// Cancel a 5-file directory copy once 3 files are done: those stay,
	// the partial 4th is removed.
	t23_line("cancel");
	fm_op_mkdir("RAM:t23/m");
	for (i = 0; i < 5; i++) {
		char path[24];
		make_name(path, "RAM:t23/m", 'f', i);
		write_pattern(path, T23_SIZE, i);
	}
	memset(&pr, 0, sizeof(pr));
	memset(&hook, 0, sizeof(hook));
	hook.cancel = 1;
	hook.cancel_after_items = 3;
	pr.update = t23_update;
	pr.user = &hook;
	r = fm_op_copy("RAM:t23/m", "RAM:t23/m2", &pr);
	check("stops", r == FM_ERR_CANCEL, r);
	check("3-kept", count_entries("RAM:t23/m2") == 3,
	      count_entries("RAM:t23/m2"));
	check("source-intact", count_entries("RAM:t23/m") == 5, 0);

	r = fm_op_delete("RAM:t23", 1, 0);
	t23_line("cleanup");
	check("tree", r == 0 && !exists("RAM:t23"), r);
	out(t23_fails ? "\ntask2.3: FAIL\n" : "\ntask2.3: PASS\n");
}

// ---- change lha-provider, task 1.1: provider registration and routing -----
// No files are needed. Always: fm_lha_ops is registered and appears in the
// provider list. Once FM_LHA_READY (task 5.1): locations inside an unknown
// "X.lha/" are claimed (copying into it would create the archive), ".LZH/"
// too, while the archive FILE "X.lha" stays with its drawer's provider (the
// AmigaDOS default), as "X.zip" does; ".zip/" goes to zip, anything else to
// the default. While claims() is dormant, .lha/.lzh must keep routing
// exactly as before. The CLI print lets a screenshot confirm the wiring.

void fm_selftest_lha_route(void) {
	const struct fm_provider_ops *list[FM_MAX_PROVIDERS];
	int n = fm_provider_list(list, FM_MAX_PROVIDERS);
	int registered = 0, i;

	if (!DOSBase || !Output())
		return;
	for (i = 0; i < n; i++)
		if (list[i] == &fm_lha_ops)
			registered = 1;
	out(registered ? "lha.route: registered" : "lha.route: NOT REGISTERED");
	if (!registered) {
		out(" FAIL\n");
		return;
	}
	if (!FM_LHA_READY) {
		// Dormant claims: every path keeps its pre-lha provider.
		const struct fm_provider_ops *p = fm_provider_for_path("DF0:x.lha");
		out(", claims dormant -> ");
		out(p && !p->claims ? "amigados default\nlha.route: PASS\n"
				    : "WRONG PROVIDER\nlha.route: FAIL\n");
		return;
	}
	{
		static const struct {
			const char *path;
			const struct fm_provider_ops *want;
		} cases[] = {
			{ "DF0:x.lha/", &fm_lha_ops },
			{ "DF0:x.LZH/inner", &fm_lha_ops },
			{ "DF0:dir/Sub.Games.lha/a/b", &fm_lha_ops },
			{ "DF0:x.zip/", &fm_zip_ops },
			{ "DF0:x.lha", 0 }, // the file itself: its drawer's provider
			{ "DF0:x.zip", 0 },
			{ "DF0:x.txt", 0 }, // the default provider (amigados)
			{ "DF0:drawer.lhh/a", 0 },
		};
		int bad = 0;

		out(":\n");
		for (i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); i++) {
			const struct fm_provider_ops *p =
				fm_provider_for_path(cases[i].path);
			int ok;
			// want==0 means "not zip, not lha" (the amigados
			// default): any provider without claims() qualifies.
			if (cases[i].want)
				ok = (p == cases[i].want);
			else
				ok = (p && !p->claims);
			bad += !ok;
			out(ok ? " ok " : " FAIL ");
			out(cases[i].path);
		}
		out(bad ? "\nlha.route: FAIL\n" : "\nlha.route: PASS\n");
	}
}

// ---- change lha-provider, task 2.1: LZ5 codec (fm_lz5) --------------------
// Raw -lh5- stream from the lhasa test suite (test/compressed/lh5.bin,
// generated into fm_lz5vec.h): 18092 bytes of output, CRC32 0x4E46F4A1.
// Checks: decode length, FNV-1a hash of the output, chunk-independence
// (512-byte feeds vs 1-byte feeds must produce identical bytes - refill
// mid-tree/mid-block must not disturb decoding), and a truncated stream
// failing cleanly instead of hanging.

#include "fm_lz5.h"
#include "fm_lz5vec.h"

struct lsrc {
	const UBYTE *p;
	ULONG left;
	ULONG chunk;
};

// Byte loop, not fm_selftest's memcpy: that one only copies src > dst,
// which matters if a source ever overlaps its destination.
static int lsrc_feed(void *ctx, UBYTE *dst, ULONG want) {
	struct lsrc *s = (struct lsrc *)ctx;
	ULONG n = s->left < want ? s->left : want;
	ULONG i;

	n = n < s->chunk ? n : s->chunk;
	for (i = 0; i < n; i++)
		dst[i] = s->p[i];
	s->p += n;
	s->left -= n;
	return (int)n;
}

static ULONG fnv1a(const UBYTE *b, ULONG n) {
	ULONG h = 2166136261UL;

	while (n--)
		h = (h ^ *b++) * 16777619UL;
	return h;
}

// Decode the whole vector: source fed in pieces of chunk bytes, output
// asked for in pieces of out bytes. Returns the bytes decoded.
static ULONG lz5_pass(struct fm_lz5 *dec, UBYTE *ring, UBYTE *data,
		      ULONG in_len, ULONG chunk, ULONG out) {
	static struct lsrc src;
	ULONG got = 0;

	src.p = fm_lz5vec_data;
	src.left = in_len;
	src.chunk = chunk;
	fm_lz5_begin(dec, lsrc_feed, &src, ring, 13, 4); // -lh5-: 8K history
	while (got < (ULONG)fm_lz5vec_usize) {
		ULONG w = (ULONG)fm_lz5vec_usize - got;
		int r = fm_lz5_run(dec, data + got, w > out ? out : w);

		if (r <= 0)
			break;
		got += (ULONG)r;
	}
	return got;
}

void fm_selftest_lz5(void) {
	static UBYTE ring[1 << 13];
	static UBYTE data[fm_lz5vec_usize];
	static struct fm_lz5 dec; // ~2.9K: not on the stack
	ULONG got;
	int bad = 0, ok;

	if (!DOSBase || !Output())
		return;
	// 512-byte source chunks (the provider window), whole output.
	got = lz5_pass(&dec, ring, data, fm_lz5vec_n, 512, fm_lz5vec_usize);
	ok = got == (ULONG)fm_lz5vec_usize
	     && fnv1a(data, fm_lz5vec_usize) == fm_lz5vec_fnv;
	bad += !ok;
	out(ok ? "lz5.512: ok\n" : "lz5.512: FAIL\n");
	// 1-byte source chunks (refills mid-code) and 7-byte output requests
	// (matches straddle calls): the same bytes.
	memset(data, 0, sizeof(data));
	got = lz5_pass(&dec, ring, data, fm_lz5vec_n, 1, 7);
	ok = got == (ULONG)fm_lz5vec_usize
	     && fnv1a(data, fm_lz5vec_usize) == fm_lz5vec_fnv;
	bad += !ok;
	out(ok ? "lz5.1byte: ok\n" : "lz5.1byte: FAIL\n");
	// A truncated stream must stop short (or fail), never hang or overrun.
	got = lz5_pass(&dec, ring, data, fm_lz5vec_n / 2, 512, fm_lz5vec_usize);
	ok = got < (ULONG)fm_lz5vec_usize;
	bad += !ok;
	out(ok ? "lz5.truncated: ok\n" : "lz5.truncated: FAIL\n");
	out(bad ? "lz5.codec: FAIL\n" : "lz5.codec: PASS\n");
}
