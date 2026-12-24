// fm_hist - where the user has been this session. See fm_hist.h.
#include "support/gcc8_c_support.h"
#include "fm_hist.h"
#include "fm_sys.h"
#include "fm_ops.h" // fm_path_same

#include <exec/types.h>
#include <string.h>

#define HIST_BYTES 1024 // ~30 typical paths
#define HIST_MAX 40

static char *buf;            // paths, NUL-terminated, back to back
static UWORD off[HIST_MAX];  // where each starts
static UWORD end;            // bytes used
static int n, cur = -1;

int fm_hist_init(void) {
	buf = (char *)fm_pool_alloc(FM_POOL_SCRATCH, HIST_BYTES);
	n = 0;
	cur = -1;
	end = 0;
	return buf != 0;
}

// Remove entry i, closing the gap.
static void remove_at(int i) {
	UWORD a = off[i], b = (UWORD)(i + 1 < n ? off[i + 1] : end), d = b - a;
	int k;
	memmove(buf + a, buf + b, (unsigned long)(end - b));
	for (k = i; k + 1 < n; k++)
		off[k] = (UWORD)(off[k + 1] - d);
	end = (UWORD)(end - d);
	n--;
	if (cur > i || cur >= n)
		cur--;
}

void fm_hist_push(const char *path) {
	int l;
	if (!buf)
		return;
	if (cur >= 0 && fm_path_same(buf + off[cur], path)
	    && !!buf[off[cur]] == !!path[0])
		return;
	while (n > cur + 1) // drop what was ahead
		remove_at(n - 1);
	l = (int)strlen(path) + 1;
	if (l > HIST_BYTES)
		return;
	while (n && (n >= HIST_MAX || end + l > HIST_BYTES))
		remove_at(0); // forget the oldest
	off[n] = end;
	memcpy(buf + end, path, (unsigned long)l);
	end = (UWORD)(end + l);
	cur = n++;
}

const char *fm_hist_peek(int dir) {
	int i = cur + dir;
	return buf && cur >= 0 && i >= 0 && i < n ? buf + off[i] : 0;
}

int fm_hist_can(int dir) {
	return fm_hist_peek(dir) != 0;
}

void fm_hist_move(int dir) {
	if (fm_hist_peek(dir))
		cur += dir;
}

void fm_hist_drop(int dir) {
	int i = cur + dir;
	if (buf && cur >= 0 && i >= 0 && i < n)
		remove_at(i); // (cur follows the entry it was on)
}
