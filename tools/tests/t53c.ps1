param([string]$Tag = 'k13', [switch]$Assign, [string]$More = 'Workbench1.3:Utilities/More')
. (Join-Path $PSScriptRoot "common.ps1")   # $dir, $shot, Corner, FocusFM
function Corner { Move-Pointer UP 2500 -Fast; Move-Pointer LEFT 2500 -Fast }
function FocusFM { Ensure-Capture; Corner; Step-Pointer DOWN 11 -Fast; Click-Amiga; Start-Sleep 1 }
Ensure-Capture
Move-Pointer RIGHT 400 -Fast; Move-Pointer LEFT 400 -Fast
if ($Assign) {
  Send-Keys 'APPS+q'; Start-Sleep 3
  Send-Text "df1:c/assign C: df1:c"; Send-Keys RETURN; Start-Sleep 4
  Send-Text "df1:c/assign LIBS: df1:libs"; Send-Keys RETURN; Start-Sleep 4
  Send-Text "filemanager.exe"; Send-Keys RETURN; Start-Sleep 20
  Ensure-Capture
}
Send-Keys 'APPS+3'; Send-Keys DOWN 2; Start-Sleep 30
# Tree: down to s (9th drawer), then pane.
Send-Keys DOWN 9; Start-Sleep 25
Send-Keys TAB; Start-Sleep 1
& $shot -Out "$dir\t53c_${Tag}_1_s.png"
# Return with nothing selected: takes row 0 (CLI-Startup, no icon) -> prompt.
Send-Keys RETURN; Start-Sleep 5
Click-Amiga -Right; Start-Sleep 3   # right button while the prompt is up
& $shot -Out "$dir\t53c_${Tag}_2_prompt.png"
Send-Keys 'APPS+x'; Send-Text $More; Start-Sleep 1
& $shot -Out "$dir\t53c_${Tag}_3_typed.png"
Send-Keys RETURN; Start-Sleep 20
& $shot -Out "$dir\t53c_${Tag}_4_more.png"
Send-Keys q; Start-Sleep 4
FocusFM; Send-Keys DOWN 1; Start-Sleep 2
& $shot -Out "$dir\t53c_${Tag}_5_after.png"
"done"
