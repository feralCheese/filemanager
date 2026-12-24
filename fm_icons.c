// fm_icons - real Workbench icons for the Large Icons view. See fm_icons.h.
#include "support/gcc8_c_support.h"
#include "fm_icons.h"
#include "fm_sys.h"
#include "fm_ops.h" // fm_path_join
#include "fm_str.h" // fm_name_cmp

#include <exec/memory.h>
#include <workbench/workbench.h>
#include <workbench/icon.h>
#include <intuition/intuition.h>
#include <intuition/imageclass.h>
#include <graphics/gfx.h>
#include <graphics/scale.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/icon.h>
#include <inline/exec.h>
#include <inline/graphics.h>
#include <inline/intuition.h>
#include <inline/icon.h>

extern struct ExecBase *SysBase;
extern struct GfxBase *GfxBase;
extern struct IntuitionBase *IntuitionBase;
extern struct Library *IconBase; // opened lazily, shared with fm_assoc

#define CACHE_MAX 64
#define CHIP_RESERVE (64UL * 1024) // keep this much chip free for the rest

struct icon_ent {
	char name[FM_MAX_NAME];
	struct DiskObject *dob;
	ULONG used;   // last use, for evicting the oldest
	UBYTE state;  // FM_ICON_*
	UBYTE laid;   // 44+: laid out for the screen
};

static struct icon_ent *cache; // CACHE_MAX entries, allocated on first use
static int ncache;
static ULONG clock;
static int tried;

static int v44(void) {
	return IconBase && IconBase->lib_Version >= 44;
}

static struct icon_ent *find(const char *name) {
	int i;
	for (i = 0; i < ncache; i++)
		if (fm_name_cmp(cache[i].name, name) == 0)
			return &cache[i];
	return 0;
}

static void drop(struct icon_ent *e) {
	if (e->dob)
		FreeDiskObject(e->dob);
	e->dob = 0;
}

int fm_icons_state(const char *name) {
	struct icon_ent *e = cache ? find(name) : 0;
	return e ? e->state : FM_ICON_UNKNOWN;
}

// A slot for name: a free one, else the least recently used.
static struct icon_ent *slot(const char *name) {
	struct icon_ent *e;
	int i, old = 0;
	if (!cache) {
		cache = (struct icon_ent *)AllocMem(CACHE_MAX * sizeof(*cache),
						    MEMF_PUBLIC | MEMF_CLEAR);
		if (!cache)
			return 0;
	}
	if (ncache < CACHE_MAX)
		e = &cache[ncache++];
	else {
		for (i = 1; i < CACHE_MAX; i++)
			if (cache[i].used < cache[old].used)
				old = i;
		e = &cache[old];
		drop(e);
	}
	for (i = 0; i < FM_MAX_NAME - 1 && name[i]; i++)
		e->name[i] = name[i];
	e->name[i] = 0;
	e->state = FM_ICON_NONE;
	e->laid = 0;
	e->used = ++clock;
	return e;
}

void fm_icons_load(struct Screen *scr, const char *dir, const char *name,
		   int has_info, int is_dir) {
	static char path[FM_MAX_PATH];
	struct icon_ent *e;
	struct Process *me = (struct Process *)FindTask(0);
	APTR old;
	int l;

	if (find(name) || !(e = slot(name)))
		return;
	if (!IconBase && !tried) { // (KS3.2 keeps it on disk: no requester)
		tried = 1;
		old = me->pr_WindowPtr;
		me->pr_WindowPtr = (APTR)-1;
		IconBase = OpenLibrary((CONST_STRPTR)"icon.library", 0);
		me->pr_WindowPtr = old;
	}
	if (!IconBase || AvailMem(MEMF_CHIP) < CHIP_RESERVE)
		return; // placeholder only
	(void)is_dir;
	l = (int)strlen(name);
	if (!dir[0]) { // a volume "Work:": its disk icon "Work:Disk"
		if (l + 5 > FM_MAX_PATH)
			return;
		memcpy(path, name, (unsigned long)l);
		memcpy(path + l, "Disk", 5);
	} else if (fm_path_join(path, dir, name))
		return;
	if (has_info == 0 && !v44())
		return; // no .info, and no default icons before 3.5
	old = me->pr_WindowPtr;
	me->pr_WindowPtr = (APTR)-1; // no requesters
	if (v44()) {
		struct TagItem t[3];
		t[0].ti_Tag = ICONGETA_FailIfUnavailable;
		// a known .info, or a volume (fallback below): fail; else the
		// default icon for the type
		t[0].ti_Data = has_info == 1 || !dir[0] ? TRUE : FALSE;
		t[1].ti_Tag = ICONGETA_Screen; // remapped for this screen
		t[1].ti_Data = (ULONG)scr;
		t[2].ti_Tag = TAG_DONE;
		e->dob = GetIconTagList((STRPTR)path, t);
		if (!e->dob && !dir[0]) { // a volume without Disk.info
			t[0].ti_Tag = ICONGETA_GetDefaultType;
			t[0].ti_Data = WBDISK;
			e->dob = GetIconTagList(0, t);
		}
		e->laid = e->dob != 0;
	} else
		e->dob = GetDiskObject((STRPTR)path);
	me->pr_WindowPtr = old;
	if (e->dob)
		e->state = FM_ICON_LOADED;
}

// The icon's size (without frame) and, before 44, its images.
static void icon_size(struct RastPort *rp, struct DiskObject *dob, WORD *w,
		      WORD *h) {
	if (v44()) {
		struct Rectangle r;
		struct TagItem t[2];
		t[0].ti_Tag = ICONDRAWA_Borderless;
		t[0].ti_Data = TRUE;
		t[1].ti_Tag = TAG_DONE;
		if (GetIconRectangleA(rp, dob, 0, &r, t)) {
			*w = (WORD)(r.MaxX - r.MinX + 1);
			*h = (WORD)(r.MaxY - r.MinY + 1);
			return;
		}
	}
	{
		struct Image *im = (struct Image *)dob->do_Gadget.GadgetRender;
		*w = im ? im->Width : 0;
		*h = im ? im->Height : 0;
	}
}

// Draw the icon with its top-left at (x, y) of rp, as it comes.
static void draw_at(struct RastPort *rp, struct DiskObject *dob, WORD x,
		    WORD y, int selected) {
	if (v44()) {
		struct TagItem t[3];
		t[0].ti_Tag = ICONDRAWA_Borderless;
		t[0].ti_Data = TRUE;
		t[1].ti_Tag = ICONDRAWA_Frameless;
		t[1].ti_Data = TRUE;
		t[2].ti_Tag = TAG_DONE;
		DrawIconStateA(rp, dob, 0, x, y,
			       selected ? IDS_SELECTED : IDS_NORMAL, t);
		return;
	}
	{
		struct Gadget *g = &dob->do_Gadget;
		struct Image *im = (struct Image *)g->GadgetRender;
		if (selected && (g->Flags & GFLG_GADGHIMAGE) && g->SelectRender)
			im = (struct Image *)g->SelectRender;
		if (!im)
			return;
		DrawImage(rp, im, (WORD)(x - im->LeftEdge), (WORD)(y - im->TopEdge));
		if (selected && !((g->Flags & GFLG_GADGHIMAGE) && g->SelectRender)) {
			// GADGHCOMP: Workbench shows a selected icon complemented
			UBYTE m = rp->DrawMode;
			SetDrMd(rp, COMPLEMENT);
			RectFill(rp, x, y, (WORD)(x + im->Width - 1),
				 (WORD)(y + im->Height - 1));
			SetDrMd(rp, m);
		}
	}
}

// A bitmap of w x h at depth d, planes from chip memory (KS2.0 has no
// AllocBitMap), cleared.
static int bm_alloc(struct BitMap *bm, WORD w, WORD h, UBYTE d) {
	int i;
	InitBitMap(bm, d, w, h);
	for (i = 0; i < d; i++) {
		bm->Planes[i] = AllocRaster(w, h);
		if (!bm->Planes[i]) {
			while (i-- > 0)
				FreeRaster(bm->Planes[i], w, h);
			return 0;
		}
		memset(bm->Planes[i], 0, (unsigned long)RASSIZE(w, h));
	}
	return 1;
}

static void bm_free(struct BitMap *bm, WORD w, WORD h) {
	int i;
	for (i = 0; i < bm->Depth; i++)
		if (bm->Planes[i])
			FreeRaster(bm->Planes[i], w, h);
}

// Too big for the area: draw it off-screen, scale it down keeping its
// proportions, and copy the result into the area (layer-safe blit).
static int draw_scaled(struct RastPort *rp, struct DiskObject *dob, WORD w,
		       WORD h, WORD x, WORD y, int selected) {
	struct BitMap src, dst;
	struct RastPort trp;
	struct BitScaleArgs bsa;
	UBYTE d = rp->BitMap->Depth > 8 ? 8 : rp->BitMap->Depth;
	ULONG sw, sh;
	int ok = 0;

	// scale factor: the smaller of the two fits
	if ((ULONG)w * FM_ICON_AREA_H > (ULONG)h * FM_ICON_AREA_W) {
		sw = FM_ICON_AREA_W;
		sh = ((ULONG)h * FM_ICON_AREA_W) / w;
	} else {
		sh = FM_ICON_AREA_H;
		sw = ((ULONG)w * FM_ICON_AREA_H) / h;
	}
	if (!sw || !sh)
		return 0;
	if (!bm_alloc(&src, w, h, d))
		return 0;
	if (bm_alloc(&dst, (WORD)sw, (WORD)sh, d)) {
		InitRastPort(&trp);
		trp.BitMap = &src;
		draw_at(&trp, dob, 0, 0, selected);
		memset(&bsa, 0, sizeof(bsa));
		bsa.bsa_SrcWidth = (UWORD)w;
		bsa.bsa_SrcHeight = (UWORD)h;
		bsa.bsa_XSrcFactor = (UWORD)w;
		bsa.bsa_YSrcFactor = (UWORD)h;
		bsa.bsa_XDestFactor = (UWORD)sw;
		bsa.bsa_YDestFactor = (UWORD)sh;
		bsa.bsa_SrcBitMap = &src;
		bsa.bsa_DestBitMap = &dst;
		BitMapScale(&bsa);
		BltBitMapRastPort(&dst, 0, 0, rp,
				  (WORD)(x + (FM_ICON_AREA_W - sw) / 2),
				  (WORD)(y + (FM_ICON_AREA_H - sh) / 2), (WORD)sw,
				  (WORD)sh, 0xC0);
		bm_free(&dst, (WORD)sw, (WORD)sh);
		ok = 1;
	}
	bm_free(&src, w, h);
	return ok;
}

int fm_icons_draw(struct RastPort *rp, const char *name, WORD x, WORD y,
		  int selected) {
	struct icon_ent *e = cache ? find(name) : 0;
	WORD w, h;
	if (!e || e->state != FM_ICON_LOADED || !e->dob)
		return 0;
	e->used = ++clock;
	icon_size(rp, e->dob, &w, &h);
	if (w <= 0 || h <= 0)
		return 0;
	if (w > FM_ICON_AREA_W || h > FM_ICON_AREA_H)
		return draw_scaled(rp, e->dob, w, h, x, y, selected);
	draw_at(rp, e->dob, (WORD)(x + (FM_ICON_AREA_W - w) / 2),
		(WORD)(y + (FM_ICON_AREA_H - h) / 2), selected);
	return 1;
}

void fm_icons_flush(void) {
	int i;
	for (i = 0; i < ncache; i++)
		drop(&cache[i]);
	ncache = 0;
}

void fm_icons_free(void) {
	fm_icons_flush();
	if (cache)
		FreeMem(cache, CACHE_MAX * sizeof(*cache));
	cache = 0;
}
