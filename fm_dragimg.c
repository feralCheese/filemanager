// fm_dragimg - the picture that follows the pointer during a drag. See
// fm_dragimg.h.
//
// The picture is composed into a 16 x IMG_H grid of the three sprite
// colours, then handed to graphics.library:
// - Kickstart 1.x/2.x: a simple sprite (GetSprite/ChangeSprite/MoveSprite)
//   whose data (control words, plane pairs) stays in our chip memory while
//   shown. FreeSprite points the hardware back at the system's blank
//   sprite (copinit->sprstop, checked in the 1.3 ROM), so the memory can
//   be reused afterwards.
// - Kickstart 3.0+: an extended sprite (AllocSpriteDataA/GetExtSpriteA/
//   ChangeExtSpriteA), which follows the sprite width and resolution the
//   system uses (AGA).
// MoveSprite takes screen coordinates and scales them for hires and
// interlaced screens itself. Sprite pixels are low resolution by default:
// two Workbench hires pixels wide.
#include "support/gcc8_c_support.h"
#include "fm_dragimg.h"

#include <exec/memory.h>
#include <graphics/gfxbase.h>
#include <graphics/sprite.h>
#include <graphics/view.h>
#include <utility/tagitem.h>
#include <proto/graphics.h>
#include <inline/exec.h>

extern struct ExecBase *SysBase;
extern struct GfxBase *GfxBase;

#define IMG_H 22       // rows
#define OFF_X 12       // screen pixels right of the pointer's hot spot
#define OFF_Y 10       // rows below it (doubled on interlaced screens)
#define CHIP_WORDS (2 + IMG_H * 2 + 2)

// Art: '.' transparent, 'K' sprite colour 2 (the pointer's dark one),
// 'W' colour 3 (its light one).
static const char *const doc[] = { // a page with a folded corner
	"KKKKK..",
	"KWWWKK.",
	"KWWWKWK",
	"KWWWKKK",
	"KWWWWWK",
	"KWKKKWK",
	"KWWWWWK",
	"KWKKKWK",
	"KWWWWWK",
	"KKKKKKK",
};
static const char *const plus[] = { // the copy mark
	"KKKKKKK",
	"KKKWKKK",
	"KKKWKKK",
	"KWWWWWK",
	"KKKWKKK",
	"KKKWKKK",
	"KKKKKKK",
};
// 3x5 digits, one row per entry, bit 2 = leftmost pixel.
static const UBYTE digit[10][5] = {
	{ 7, 5, 5, 5, 7 }, { 2, 6, 2, 2, 7 }, { 7, 1, 7, 4, 7 },
	{ 7, 1, 3, 1, 7 }, { 5, 5, 7, 1, 1 }, { 7, 4, 7, 1, 7 },
	{ 7, 4, 7, 5, 7 }, { 7, 1, 1, 2, 2 }, { 7, 5, 7, 5, 7 },
	{ 7, 5, 7, 1, 7 },
};

static UBYTE grid[IMG_H][16];
static UWORD *chip;            // 1.x/2.x: the sprite data; 3.0+: the planes
static struct SimpleSprite ss; // 1.x/2.x
static struct ExtSprite *es;   // 3.0+
static WORD num = -1;          // the hardware sprite held, -1 none
static int failed;             // no sprite this drag: do not keep asking
static struct ViewPort *vp;
static ULONG shown_n;
static int shown_copy;

#define ROWS(a) ((int)(sizeof(a) / sizeof((a)[0])))

static int v39(void) {
	return GfxBase->LibNode.lib_Version >= 39;
}

static void put(int x0, int y0, const char *const *art, int rows) {
	int x, y;
	for (y = 0; y < rows; y++) {
		const char *r = art[y];
		for (x = 0; r[x]; x++) {
			int c = r[x] == 'K' ? 2 : r[x] == 'W' ? 3 : 0;
			if (c && x0 + x < 16 && y0 + y < IMG_H)
				grid[y0 + y][x0 + x] = (UBYTE)c;
		}
	}
}

static void compose(ULONG count, int copy) {
	int x, y;
	for (y = 0; y < IMG_H; y++)
		for (x = 0; x < 16; x++)
			grid[y][x] = 0;
	if (count > 1) { // a stack: back page first
		put(6, 0, doc, ROWS(doc));
		put(4, 2, doc, ROWS(doc));
		put(2, 4, doc, ROWS(doc));
		if (copy)
			put(0, 9, plus, ROWS(plus));
	} else {
		put(2, 0, doc, ROWS(doc));
		if (copy)
			put(0, 5, plus, ROWS(plus));
	}
	if (count > 1) { // the number, right-aligned in a dark box
		char d[3];
		ULONG v = count > 999 ? 999 : count;
		int n = 0, i, w, bx;
		while (v && n < 3) {
			d[n++] = (char)(v % 10);
			v /= 10;
		}
		w = n * 4 + 1;
		bx = 16 - w;
		for (y = 15; y < 22; y++)
			for (x = bx; x < 16; x++)
				grid[y][x] = 2;
		for (i = 0; i < n; i++) { // d[] holds the digits backwards
			int dx = bx + 1 + (n - 1 - i) * 4;
			for (y = 0; y < 5; y++)
				for (x = 0; x < 3; x++)
					if (digit[(int)d[i]][y] & (4 >> x))
						grid[16 + y][dx + x] = 3;
		}
	}
}

// grid -> the two planes, at p0[row * step] and p1[row * step].
static void planes(UWORD *p0, UWORD *p1, int step) {
	int x, y;
	for (y = 0; y < IMG_H; y++) {
		UWORD a = 0, b = 0;
		for (x = 0; x < 16; x++) {
			UWORD bit = (UWORD)(0x8000 >> x);
			if (grid[y][x] & 1)
				a |= bit;
			if (grid[y][x] & 2)
				b |= bit;
		}
		p0[y * step] = a;
		p1[y * step] = b;
	}
}

// 1.x/2.x: the simple sprite data in chip (control words set by
// ChangeSprite/MoveSprite).
static void simple_data(void) {
	chip[0] = chip[1] = 0;
	planes(chip + 2, chip + 3, 2);
	chip[2 + IMG_H * 2] = chip[3 + IMG_H * 2] = 0;
}

// 3.0+: a new extended sprite from the grid (graphics copies the planes).
static struct ExtSprite *ext_data(void) {
	struct BitMap bm;
	struct TagItem t[2];
	planes(chip, chip + IMG_H, 1);
	InitBitMap(&bm, 2, 16, IMG_H);
	bm.Planes[0] = (PLANEPTR)chip;
	bm.Planes[1] = (PLANEPTR)(chip + IMG_H);
	t[0].ti_Tag = SPRITEA_Width;
	t[0].ti_Data = 16;
	t[1].ti_Tag = TAG_DONE;
	return AllocSpriteDataA(&bm, t);
}

void fm_dragimg_move(struct Window *w) {
	struct Screen *s;
	WORD y;
	if (num < 0 || !w)
		return;
	s = w->WScreen;
	y = (WORD)(s->MouseY + ((vp->Modes & LACE) ? OFF_Y * 2 : OFF_Y));
	MoveSprite(vp, es ? &es->es_SimpleSprite : &ss,
		   (WORD)(s->MouseX + OFF_X), y);
}

void fm_dragimg_show(struct Window *w, ULONG count, int copy) {
	copy = copy != 0;
	if (!w || failed)
		return;
	if (num >= 0 && count == shown_n && copy == shown_copy)
		return;
	if (!chip) {
		chip = (UWORD *)AllocMem(CHIP_WORDS * sizeof(UWORD), MEMF_CHIP);
		if (!chip) {
			failed = 1;
			return;
		}
	}
	compose(count, copy);
	if (num < 0) { // take sprite 1 (it shares the pointer's colours)
		vp = &w->WScreen->ViewPort;
		if (v39()) {
			struct TagItem t[2];
			es = ext_data();
			if (es) {
				t[0].ti_Tag = GSTAG_SPRITE_NUM;
				t[0].ti_Data = 1;
				t[1].ti_Tag = TAG_DONE;
				num = (WORD)GetExtSpriteA(es, t);
				if (num < 0) {
					FreeSpriteData(es);
					es = 0;
				}
			}
		} else {
			simple_data();
			ss.height = IMG_H;
			ss.x = ss.y = 0;
			num = (WORD)GetSprite(&ss, 1);
			if (num >= 0)
				ChangeSprite(vp, &ss, chip);
		}
		if (num < 0) {
			num = -1;
			failed = 1; // sprite 1 is busy: no picture this drag
			return;
		}
	} else if (es) { // a new image: swap the extended sprite
		struct ExtSprite *n = ext_data();
		if (n) {
			ChangeExtSpriteA(vp, es, n, 0);
			FreeSpriteData(es);
			es = n;
		}
	} else { // the simple sprite's data in place
		simple_data();
		ChangeSprite(vp, &ss, chip);
	}
	shown_n = count;
	shown_copy = copy;
	fm_dragimg_move(w);
}

void fm_dragimg_hide(void) {
	if (num >= 0)
		FreeSprite(num); // back to the blank sprite
	num = -1;
	if (es)
		FreeSpriteData(es);
	es = 0;
	failed = 0;
}

void fm_dragimg_free(void) {
	fm_dragimg_hide();
	if (chip)
		FreeMem(chip, CHIP_WORDS * sizeof(UWORD));
	chip = 0;
}
