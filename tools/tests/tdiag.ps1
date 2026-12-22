. (Join-Path $PSScriptRoot "common.ps1")   # $dir, $shot, Corner, FocusFM
Ensure-Capture
Send-Keys ESC; Start-Sleep 3
& $shot -Out "$dir\tdiag_0.png"
Send-Keys TAB; Start-Sleep 2
Send-Keys DOWN 8; Start-Sleep 45
& $shot -Out "$dir\tdiag_1.png"
"done"
