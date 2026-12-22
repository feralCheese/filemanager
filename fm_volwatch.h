// fm_volwatch - when to look at the volume list again after a disk was
// inserted or removed (change volume-events).
//
// Intuition reports a disk change at once (IDCMP_DISKINSERTED /
// IDCMP_DISKREMOVED), but the new volume appears in the DOS list only
// after its filesystem has read the disk - a moment later, longer while it
// validates. So after each event the volumes are checked again every half
// second for a few seconds, timed with timer.device (UNIT_VBLANK, any
// Kickstart), which also works while the window is inactive (IntuiTicks
// would not). Without timer.device the event's own check still happens.
#pragma once

#include <exec/types.h>

int fm_volwatch_open(void);   // 1 if the timer is available
void fm_volwatch_close(void);
ULONG fm_volwatch_sigmask(void);
// A disk event happened: arrange the follow-up checks.
void fm_volwatch_event(void);
// Call after Wait(): 1 when a follow-up check is due now.
int fm_volwatch_due(void);
