param([string]$Tag = 'k13', [switch]$Assign)
. (Join-Path $PSScriptRoot "common.ps1")   # $dir, $shot, Corner, FocusFM
function Corner { Move-Pointer UP 2500 -Fast; Move-Pointer LEFT 2500 -Fast }
# Give the file manager the focus back: click its status line (no-op spot).
function FocusFM { Ensure-Capture; Corner; Step-Pointer DOWN 11 -Fast; Click-Amiga; Start-Sleep 1 }
Ensure-Capture
Move-Pointer RIGHT 400 -Fast; Move-Pointer LEFT 400 -Fast
if ($Assign) { # KS1.3: Run and icon.library come from the Workbench disk
  Send-Keys 'APPS+q'; Start-Sleep 3
  Send-Text "df1:c/assign C: df1:c"; Send-Keys RETURN; Start-Sleep 4
  Send-Text "df1:c/assign LIBS: df1:libs"; Send-Keys RETURN; Start-Sleep 4
  Send-Text "filemanager.exe"; Send-Keys RETURN; Start-Sleep 20
  Ensure-Capture
}
Send-Keys 'APPS+3'; Send-Keys DOWN 2; Start-Sleep 30
# 1. Double-click the first row (drawer c).
Corner; Step-Pointer RIGHT 5 -Fast; Step-Pointer DOWN 2 -Fast; Start-Sleep 1
Click-Amiga; Click-Amiga; Start-Sleep 40
& $shot -Out "$dir\t53_${Tag}_1_dblclick.png"
# 2. Back up (tree Left = parent), then Return on Utilities (13th row).
Send-Keys TAB; Send-Keys LEFT; Start-Sleep 30
Send-Keys TAB; Send-Keys DOWN 12; Start-Sleep 1
& $shot -Out "$dir\t53_${Tag}_2_sel.png"
Send-Keys RETURN; Start-Sleep 30
& $shot -Out "$dir\t53_${Tag}_3_utilities.png"
# 3. Calculator.info has no icon of its own -> "Open With" prompt -> More.
Send-Keys DOWN 1; Start-Sleep 1; Send-Keys RETURN; Start-Sleep 3
Send-Keys 'APPS+x'; Send-Text "Workbench1.3:Utilities/More"; Start-Sleep 1
& $shot -Out "$dir\t53_${Tag}_4_prompt.png"
Send-Keys RETURN; Start-Sleep 15
& $shot -Out "$dir\t53_${Tag}_5_more.png"
Send-Keys q; Start-Sleep 3
# 4. Clock (a tool with an icon) starts from its .info.
FocusFM
Send-Keys DOWN 1; Start-Sleep 1; Send-Keys RETURN; Start-Sleep 15
& $shot -Out "$dir\t53_${Tag}_6_clock.png"
"done"
