param([string]$Tag = 'k13')
. (Join-Path $PSScriptRoot "common.ps1")   # $dir, $shot, Corner, FocusFM
function Corner { Move-Pointer UP 2500 -Fast; Move-Pointer LEFT 2500 -Fast }
function FocusFM { Ensure-Capture; Corner; Step-Pointer DOWN 11 -Fast; Click-Amiga; Start-Sleep 1 }
FocusFM
# Tree: Utilities -> s (4 up); pane follows.
& $shot -Out "$dir\t53b_${Tag}_0_focus.png"
Send-Keys UP 4; Start-Sleep 20
Send-Keys TAB; Start-Sleep 1
& $shot -Out "$dir\t53b_${Tag}_1_s.png"
# Row 0 (CLI-Startup, no icon) -> Open With prompt.
Send-Keys RETURN; Start-Sleep 4
# Right button while the prompt is up: must not freeze input.
Click-Amiga -Right; Start-Sleep 2
Send-Text "Workbench1.3:Utilities/More"; Start-Sleep 1
& $shot -Out "$dir\t53b_${Tag}_2_prompt.png"
Send-Keys RETURN; Start-Sleep 20
& $shot -Out "$dir\t53b_${Tag}_3_more.png"
Send-Keys q; Start-Sleep 3
FocusFM; Start-Sleep 2
& $shot -Out "$dir\t53b_${Tag}_4_after.png"
"done"

