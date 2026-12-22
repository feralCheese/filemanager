# Post-change requests: menu separators, tree icons/expanders, Properties
# cards. Restarts WinUAE; typing starts ~60 s after launch, runs ~4 min.
#   .\t-props.ps1 -Config A500-512K.uae -Tag pk13
#   .\t-props.ps1 -Config A1200-KS32.uae -Tag pk32
#   .\t-props.ps1 -Config FM-A500-030.uae -Tag p030
#   .\t-props.ps1 -Config FM-A4000-060.uae -Tag p060
# Expected (shots in $env:FM_SHOTS, default %TEMP%\fm-shots):
#   <tag>_1_file/_2_edit/_3_view: separator lines between groups (KS1.3 thin
#     lines, KS3.2 GadTools bar labels); View: Unsorted + Drawers First ticked.
#   <tag>_4_tree: ">"/"v" expanders, computer/floppy/drawer icons (KS3.2 colour).
#   <tag>_5_vol: volume card: Floppy disk, DF0:, capacity, used %, free, bar.
#   <tag>_6_zip: ZipTest in disk order (no sort mark).
#   <tag>_7_file: card for the first ZipTest entry: "ZIP archive", packed size.
#   <tag>_8_drawer: card for ZipTest (Folder.zip...): contains N files/drawers.
param([string]$Config = 'A500-512K.uae', [string]$Tag = 'pk13')
. (Join-Path $PSScriptRoot 'common.ps1')
# The k3x and 060 floppies have an extra Libs drawer before S and ZipTest.
$extra = if ($Config -match 'KS3|060') { 1 } else { 0 }

# Hold the right button on the screen title bar, $Steps fast steps right
# (0 File, 1 Edit, 3 View), drop the menu, screenshot, release on the bar.
function Drop-Menu([int]$Steps, [string]$Name) {
  Corner
  Key-Down 'LAMIGA'; Key-Down 'RALT'; Start-Sleep 1
  if ($Steps) { Send-Keys 'LSHIFT+RIGHT' $Steps }
  Send-Keys 'DOWN' 3; Start-Sleep 2
  Shot $Name
  Send-Keys 'UP' 6; Start-Sleep 1
  Key-Up 'RALT'; Key-Up 'LAMIGA'; Start-Sleep 2
  Release-Modifiers
}
function Card([string]$Name, [int]$Wait = 8) {
  Send-Keys 'APPS+s'; Start-Sleep $Wait; Shot $Name
  Send-Keys ESC; Start-Sleep 4
}

Start-Uae -Config $Config
Ensure-Capture
Move-Pointer RIGHT 400 -Fast; Move-Pointer LEFT 400 -Fast
Drop-Menu 0 "${Tag}_1_file"
Drop-Menu 1 "${Tag}_2_edit"
Drop-Menu 3 "${Tag}_3_view"
Send-Keys 'APPS+3'; Start-Sleep 3          # details view

Send-Keys DOWN; Start-Sleep 20             # FILEMANAGER:
Send-Keys RIGHT; Start-Sleep 10
Shot "${Tag}_4_tree"
Card "${Tag}_5_vol"                        # nothing selected: the volume
for ($i = 0; $i -lt 3 + $extra; $i++) { Send-Keys DOWN; Start-Sleep 8 }
Start-Sleep 20                             # ZipTest
Shot "${Tag}_6_zip"
Card "${Tag}_8_drawer" 15                  # nothing selected: ZipTest itself
Send-Keys TAB; Start-Sleep 2               # focus the list
Send-Keys SPACE; Start-Sleep 2             # select the cursor entry
Card "${Tag}_7_file"
"done"
