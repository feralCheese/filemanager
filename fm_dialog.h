// fm_dialog - small modal dialogs for commands (task 4.2), KS1.3 Intuition
// only: a name prompt (string gadget), a yes/no requester and a popup
// (context) menu.
#pragma once

#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/sghooks.h>
#include <utility/hooks.h>

// Esc in a string gadget (change address-toolbar): on 2.0+ the gadget
// ends with GADGETUP Code FM_ESC_CODE; on 1.3 the character itself is
// typed into the buffer. fm_string_esc sets the 2.0+ hook up on g (the
// caller keeps sx, hook and work, FM-sized, as long as the gadget lives).
#define FM_ESC_CODE 0x1B
void fm_string_esc(struct Gadget *g, struct StringInfo *si,
		   struct StringExtend *sx, struct Hook *hook, UBYTE *work);

// Ask for a name. buf holds the initial text and receives the result
// (max bytes including the NUL). Return in the text field or OK accepts,
// Cancel / Esc (outside the field) declines. Returns 1 on OK.
int fm_ask_string(struct Window *parent, const char *title,
		  const char *prompt, char *buf, int max);

// Yes/no requester (AutoRequest; on KS1.3 Left-Amiga+V / +B answer it from
// the keyboard). Returns 1 for yes.
int fm_confirm(struct Window *parent, const char *line1, const char *line2,
	       const char *yes, const char *no);

// Popup menu at screen position (x, y). enabled[i] == 0 shows item i
// ghosted and unselectable; items[i] == NULL is a separator line (pass
// enabled 0 for it). At most 32 rows. Hold-and-release with the right button, a left
// click, or Up/Down + Return pick an item; Esc or clicking elsewhere
// cancels. Returns the item index or -1.
int fm_popup(struct Window *parent, WORD x, WORD y,
	     const char *const items[], const UBYTE enabled[], int n);

// Protection bits editor: one checkbox per flag in avail (h s p a r w e d,
// KS1.3 List order); a click or the flag's letter toggles it, Return = OK,
// Esc = Cancel. `what` is the header line (file name or item count).
// *prot is the starting state and receives the result. Returns 1 on OK.
int fm_edit_prot(struct Window *parent, const char *title, const char *what,
		 ULONG avail, ULONG *prot);

// Properties card: a window of "label: value" lines with an OK button,
// for information only. Lines can be redrawn while it is open (live
// counts); fm_card_poll() lets the caller keep working until the user
// closes it with OK, the close gadget, Return or Esc. One card at a time.
#define FM_CARD_MAX_LINES 12
int fm_card_open(struct Window *parent, const char *title, int lines);
void fm_card_line(int i, const char *label, const char *value);
// A bar over the value column of line i: part of whole filled.
void fm_card_bar(int i, ULONG part, ULONG whole);
int fm_card_poll(void);  // 1 = closed by the user (non-blocking)
void fm_card_wait(void); // until closed
void fm_card_close(void);

// Drawer picker for Copy To / Move To: lists the drawers (and archives) of
// a location, beside a column of the volumes (a click jumps there) and
// under a text field with the location (type a path or a volume name,
// Return goes there); a click selects, a double-click or Right opens,
// Parent / Left / Backspace go up, OK or Return confirms the selected
// drawer (or, with none selected, the location shown), Cancel / Esc / the
// close gadget back out. what is the header line ("Copy 3 items
// to:"), ok_label the OK button's text. path holds the starting location
// ("" = the volumes) and receives the choice (FM_MAX_PATH bytes).
// Returns 1 chosen, 0 cancelled, -1 could not open (memory).
int fm_pick_drawer(struct Window *parent, const char *title, const char *what,
		   const char *ok_label, char *path);

// Wait pointer on window w (on = 1) or the normal one back (0). 3.0+ uses
// Intuition's busy pointer (shown after a short delay), earlier Kickstarts
// a clock sprite. fm_busy_free() at exit.
void fm_busy_pointer(struct Window *w, int on);
void fm_busy_free(void);
