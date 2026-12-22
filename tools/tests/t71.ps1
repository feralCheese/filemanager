# Task 7.1: the same pass on the KS1.3 512K baseline and on the KS3.2
# large-RAM config (2 MB chip + 8 MB fast), to compare the runtime-enhanced
# paths with their fallbacks. Restarts WinUAE; typing starts ~60 s after
# launch and runs ~5 minutes (includes held right-button menu drops).
#   .\t71.ps1 -Config A500-512K.uae -Tag k13
#   .\t71.ps1 -Config A1200-KS32.uae -Tag k32
# Expected (shots in $env:FM_SHOTS, default %TEMP%\fm-shots):
#   <tag>_1_file, _2_view, _3_view_details: KS1.3 classic menus; KS3.2
#     GadTools "New Look" menus; View checkmark moves Icons -> Details.
#   <tag>_4_ziptest, _5_wbroot, _6_s: icon view. KS1.3 plain pages; KS3.2
#     archive (zip parcel), .info ("i") and script (">_") icons.
#   <tag>_7_pools: pool report after Quit (needs the make-adf.ps1 -Report
#     floppies; a normal build prints nothing). KS1.3: base sizes, chip,
#     "kick=1 big=0 enh=0". KS3.2: entries/tree x4, fast, "kick=3 big=1 enh=1".
param([string]$Config = 'A500-512K.uae', [string]$Tag = 'k13')
. (Join-Path $PSScriptRoot 'common.ps1')
# filemanager-k3x.adf (KS3.x configs) has an extra Libs drawer.
$extra = if ($Config -like '*KS3*') { 1 } else { 0 }

# Hold the right button (LAmiga+RAlt) on the screen title bar, $Steps fast
# steps right (0 = File, 2 = View), screenshot, release back on the bar.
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

Start-Uae -Config $Config
Ensure-Capture
Move-Pointer RIGHT 400 -Fast; Move-Pointer LEFT 400 -Fast
Drop-Menu 0 "${Tag}_1_file"
Drop-Menu 2 "${Tag}_2_view"
Send-Keys 'APPS+3'; Start-Sleep 3
Drop-Menu 2 "${Tag}_3_view_details"
Send-Keys 'APPS+1'; Start-Sleep 2

Send-Keys DOWN; Start-Sleep 20             # FILEMANAGER:
Send-Keys RIGHT; Start-Sleep 10
for ($i = 0; $i -lt 3 + $extra; $i++) { Send-Keys DOWN; Start-Sleep 8 }
Start-Sleep 25                             # ZipTest
Shot "${Tag}_4_ziptest"
Send-Keys DOWN; Start-Sleep 40             # Workbench1.3:
Shot "${Tag}_5_wbroot"
Send-Keys RIGHT; Start-Sleep 8
for ($i = 0; $i -lt 9; $i++) { Send-Keys DOWN; Start-Sleep 6 }
Start-Sleep 20                             # Workbench1.3:s
Shot "${Tag}_6_s"

Send-Keys 'APPS+q'; Start-Sleep 6          # pool report on the CLI
Shot "${Tag}_7_pools"
"done"
