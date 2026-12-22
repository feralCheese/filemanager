# Task 7.3 memory audit on the stock A500 (KS1.3, 512K chip, the boot CLI's
# default 4000-byte stack): a session through everything that allocates or
# goes deep, then Quit, so the CLI shows the pool report and the audit lines
# (chip at start / low-water / largest block, stack peak, cache sizes).
# Rebuild the floppies first with the reports in (make-adf.ps1 -Report; a
# normal build is silent): the run writes to them.
# Restarts WinUAE; typing starts ~60 s after launch and runs ~14 minutes.
param([string]$Config = 'A500-512K.uae', [string]$Tag = 'a')
. (Join-Path $PSScriptRoot 'common.ps1')
function Steps([string]$Key, [int]$N, [int]$Wait) { for ($i = 0; $i -lt $N; $i++) { Send-Keys $Key; Start-Sleep $Wait } }

Start-Uae -Config $Config
Ensure-Capture
Move-Pointer RIGHT 400 -Fast; Move-Pointer LEFT 400 -Fast
Send-Keys 'APPS+3'; Start-Sleep 2
Send-Keys DOWN; Start-Sleep 20               # FILEMANAGER:
Send-Keys RIGHT; Start-Sleep 10
Steps DOWN 3 8; Start-Sleep 10               # ZipTest
Send-Keys RIGHT; Start-Sleep 25
Steps DOWN 5 8; Start-Sleep 20               # deflate.zip

# 1. Inflate: dynamic.txt -> ZipTest (progress dialog). Focus ends on tree.
Send-Keys TAB; Start-Sleep 1
Send-Keys DOWN; Start-Sleep 2
Send-Keys 'APPS+t'; Start-Sleep 2
Steps UP 5 1
Send-Keys RETURN; Start-Sleep 50
Shot "${Tag}_1_inflate"

# 2. A listing larger than the pane cache: many.zip, paged to the end.
Steps DOWN 4 10; Start-Sleep 50              # dos Folder inflbad many
Send-Keys TAB; Start-Sleep 1
for ($i = 0; $i -lt 20; $i++) { Send-Keys 'LSHIFT+DOWN'; Start-Sleep 2 }
Start-Sleep 60
Shot "${Tag}_2_many"
Send-Keys TAB; Start-Sleep 1
Steps UP 9 10; Start-Sleep 20                # tree: ZipTest

# 3. Deflate: Create Archive from dynamic.txt (Archive.zip), then test it.
Send-Keys TAB; Start-Sleep 1
Send-Keys DOWN 7; Start-Sleep 2              # dynamic.txt
Send-Keys 'APPS+p'; Start-Sleep 4
Send-Keys RETURN; Start-Sleep 70             # "Archive.zip" (prefilled)
Shot "${Tag}_3_packed"
# Create Archive has no destination pick: the pane keeps the focus.
Send-Keys DOWN 2; Start-Sleep 2              # Folder.zip amiga.zip Archive.zip
Send-Keys 'APPS+y'; Start-Sleep 50
Shot "${Tag}_4_tested"

# 4. Recursive find over ZipTest, stopped with Esc; then the attribute
#    dialog on a result, cancelled. (Test and Find keep the pane focus.)
Send-Keys 'APPS+f'; Start-Sleep 4
Send-Keys 'APPS+x'; Send-Text '#?'; Send-Keys RETURN; Start-Sleep 4
Send-Keys 'LAMIGA+v'; Start-Sleep 40          # "search inside drawers": yes
Send-Keys ESC; Start-Sleep 5
Shot "${Tag}_5_find"
Send-Keys DOWN; Start-Sleep 2
Send-Keys 'APPS+i'; Start-Sleep 4
Shot "${Tag}_6_attrs"
Send-Keys ESC; Start-Sleep 3

# 5. Clipboard: copy amiga.zip, paste into FILEMANAGER: (internal buffer).
Send-Keys TAB; Start-Sleep 1
Send-Keys UP; Start-Sleep 25                 # tree: S
Send-Keys DOWN; Start-Sleep 25               # tree: ZipTest (plain listing)
Send-Keys TAB; Start-Sleep 1
Send-Keys DOWN; Start-Sleep 2                # amiga.zip
Send-Keys 'APPS+c'; Start-Sleep 3
Send-Keys TAB; Start-Sleep 1
Steps UP 3 10; Start-Sleep 15                # tree: FILEMANAGER:
Send-Keys 'APPS+v'; Start-Sleep 20
Shot "${Tag}_7_paste"

Send-Keys 'APPS+q'; Start-Sleep 8            # pool report + audit on the CLI
Shot "${Tag}_8_report"
"done"
