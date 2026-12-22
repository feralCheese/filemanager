// fm_find - streaming find-files (task 5.2). See fm_find.h.
//
// Depth-first walk with an explicit stack of open directory handles (no C
// recursion, so the stack cost is fixed); depth is bounded by FIND_DEPTH
// and, below that, by the provider's open-directory table - a directory
// that cannot be opened is skipped, not fatal.
#include "support/gcc8_c_support.h"
#include "fm_str.h"
#include "fm_find.h"
#include "fm_provider.h"
#include "fm_ops.h"
#include "fm_pane.h"

#define FIND_DEPTH 6     // directory levels open at once
#define STEP_ENTRIES 4   // entries per fm_find_step

struct frame {
	struct fm_file *d;
	UWORD len;           // path length to restore when popping
};

static struct frame stack[FIND_DEPTH];
static int depth;
static const struct fm_provider_ops *prov;
static char path[FM_MAX_PATH];
static UWORD root_len;
static char pat[FM_MAX_NAME];
static int recurse_on, active;
static ULONG found;

int fm_find_active(void) { return active; }
ULONG fm_find_found(void) { return found; }
const char *fm_find_pattern(void) { return pat; }

#define lower fm_lower

int fm_find_match(const char *p, const char *s) {
	// Iterative wildcard match with single backtrack point for '*'.
	const char *star = 0, *resume = 0;
	while (*s) {
		if (*p == '*') {
			star = ++p;
			resume = s;
		} else if (*p == '?' || (*p && lower(*p) == lower(*s))) {
			p++;
			s++;
		} else if (star) {
			p = star;
			s = ++resume;
		} else
			return 0;
	}
	while (*p == '*')
		p++;
	return *p == 0;
}

// Open path as a new level; returns 1 if it was entered.
static int push_dir(void) {
	struct fm_file *d;
	if (depth >= FIND_DEPTH)
		return 0; // too deep: skip this branch
	d = prov->opendir(path);
	if (!d)
		return 0; // unreadable (or no free handle): skip it
	stack[depth].d = d;
	stack[depth].len = (UWORD)strlen(path);
	depth++;
	return 1;
}

void fm_find_stop(void) {
	while (depth > 0) {
		depth--;
		prov->closedir(stack[depth].d);
	}
	active = 0;
}

int fm_find_start(const char *root, const char *pattern, int recurse) {
	int i, o = 0;

	fm_find_stop();
	prov = fm_provider_for_path(root);
	if (!prov)
		return FM_ERR_NOTSUP;
	for (i = 0; root[i] && i < FM_MAX_PATH - 1; i++)
		path[i] = root[i];
	path[i] = 0;
	root_len = (UWORD)i;
	// "#?" is the AmigaDOS spelling of '*'.
	for (i = 0; pattern[i] && o < FM_MAX_NAME - 1; i++) {
		if (pattern[i] == '#' && pattern[i + 1] == '?') {
			pat[o++] = '*';
			i++;
		} else
			pat[o++] = pattern[i];
	}
	pat[o] = 0;
	recurse_on = recurse;
	found = 0;
	push_dir();
	if (!depth)
		return prov->error();
	active = 1;
	return 0;
}

int fm_find_step(void) {
	struct fm_entry e;
	int n;

	for (n = 0; active && n < STEP_ENTRIES; n++) {
		struct frame *f = &stack[depth - 1];
		LONG r = prov->readdir(f->d, &e);

		if (r <= 0) { // this directory is done (or unreadable): pop it
			prov->closedir(f->d);
			depth--;
			if (depth == 0) {
				active = 0;
				break;
			}
			path[stack[depth - 1].len] = 0;
			continue;
		}
		if (fm_find_match(pat, (const char *)e.name)) {
			const char *rel = path + root_len;
			if (*rel == '/')
				rel++;
			found++;
			fm_pane_results_add(rel, &e);
		}
		if (e.is_dir && recurse_on) {
			int len = (int)strlen(path);
			if (fm_path_join(path, path, (const char *)e.name) == 0
				&& !push_dir())
				path[len] = 0; // not entered: restore the path
		}
	}
	return active;
}
