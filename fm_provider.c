// fm_provider - registry routing locations to providers (design D3).
#include "support/gcc8_c_support.h"
#include "fm_provider.h"

static const struct fm_provider_ops *providers[FM_MAX_PROVIDERS];
static int provider_count;

void fm_provider_register(const struct fm_provider_ops *ops) {
	if (ops && provider_count < FM_MAX_PROVIDERS)
		providers[provider_count++] = ops;
}

const struct fm_provider_ops *fm_provider_for_path(const char *path) {
	const struct fm_provider_ops *best = 0, *fallback = 0;
	int best_score = 0, i;

	for (i = 0; i < provider_count; i++) {
		const struct fm_provider_ops *p = providers[i];
		if (!p->claims) {
			if (!fallback)
				fallback = p;
			continue;
		}
		{
			int score = p->claims(path);
			if (score > best_score) {
				best_score = score;
				best = p;
			}
		}
	}
	return best ? best : fallback;
}

int fm_provider_list(const struct fm_provider_ops **out, int max) {
	int i;
	for (i = 0; i < provider_count && i < max; i++)
		out[i] = providers[i];
	return provider_count;
}

int fm_provider_browsable(const char *path) {
	char loc[FM_MAX_PATH];
	const struct fm_provider_ops *inner;
	int n = (int)strlen(path);

	if (n == 0 || n >= FM_MAX_PATH - 1 || path[n - 1] == '/'
	    || path[n - 1] == ':')
		return 0;
	memcpy(loc, path, (unsigned long)n);
	loc[n] = '/';
	loc[n + 1] = 0;
	inner = fm_provider_for_path(loc);
	return inner && inner->claims && inner != fm_provider_for_path(path);
}

int fm_provider_roots(char name[][FM_MAX_NAME], char dev[][FM_MAX_DEV],
		      int max) {
	int i, n = 0;
	for (i = 0; i < provider_count && n < max; i++) {
		int r;
		if (!providers[i]->roots)
			continue;
		r = providers[i]->roots(name + n, dev + n, max - n);
		if (r > 0)
			n += r;
	}
	return n;
}

int fm_provider_drive_kind(const char *dev) {
	int i;
	for (i = 0; i < provider_count; i++)
		if (providers[i]->drive_kind)
			return providers[i]->drive_kind(dev);
	return FM_DRIVE_HD;
}

int fm_provider_canonical(const char *in, char *out) {
	int i;
	for (i = 0; i < provider_count; i++)
		if (providers[i]->canonical)
			return providers[i]->canonical(in, out);
	return FM_ERR_NOTFOUND;
}

const struct fm_provider_ops *fm_provider_archiver(int k) {
	int i;
	for (i = 0; i < provider_count; i++)
		if (providers[i]->archive_ext && k-- == 0)
			return providers[i];
	return 0;
}
