# Capture the WinUAE window to shot.png. Requires uae-input.ps1 dot-sourced
# in the same session (rebinds the window handle fresh each call since
# dot-sourcing happens per process).
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$u = Split-Path $PSScriptRoot -Parent | Join-Path -ChildPath 'tools\uae-input.ps1'
. $u
$p = Get-Process winuae64 -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
if (-not $p) { throw 'WinUAE window not found' }
[UaeM]::h = $p.MainWindowHandle
Start-Sleep -Milliseconds 200
$r = New-Object UaeM+RECT
[UaeM]::GetWindowRect([UaeM]::h, [ref]$r) | Out-Null
$w = $r.Rt - $r.L; $h = $r.B - $r.T
if ($w -le 0 -or $h -le 0) { throw "bad window rect $w x $h" }
$bmp = New-Object System.Drawing.Bitmap($w, $h)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.CopyFromScreen($r.L, $r.T, 0, 0, $bmp.Size)
$bmp.Save('C:\RetroDev\projects\amiga\winuae\shot.png')
$g.Dispose(); $bmp.Dispose()
'shot saved'