// Reference check: extract (or test) an archive with the lhasa library,
// the second independent LHA implementation used by check-lha-host.py.
// Usage: lhasa_x ARCH OUTDIR   -> files under OUTDIR; exit 1 on any failure.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <direct.h>
#include "lhasa.h"

int main(int argc, char **argv) {
	FILE *f;
	LHAInputStream *in;
	LHAReader *r;
	LHAFileHeader *h;
	int bad = 0;

	if (argc < 3 || !(f = fopen(argv[1], "rb")))
		return 2;
	in = lha_input_stream_from_FILE(f);
	r = lha_reader_new(in);
	if (_chdir(argv[2]))
		return 2;
	while ((h = lha_reader_next_file(r)) != NULL) {
		if (h->path) { // the CLI creates parent drawers itself
			char p[1024], *q;
			snprintf(p, sizeof(p), "%s", h->path);
			for (q = p; *q; q++)
				if (*q == '/') {
					*q = 0;
					if (*p)
						_mkdir(p);
					*q = '/';
				}
		}
		if (!lha_reader_extract(r, NULL, NULL, NULL)) {
			printf("FAIL %s%s\n", h->path ? h->path : "",
			       h->filename ? h->filename : "");
			bad = 1;
		}
	}
	lha_reader_free(r);
	lha_input_stream_free(in);
	return bad;
}
