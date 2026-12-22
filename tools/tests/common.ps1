# Shared setup for the WinUAE test scripts. Dot-source it.
# Screenshots go to $env:FM_SHOTS (default %TEMP%\fm-shots), so the scripts
# no longer depend on one session's scratchpad path.
$dir = if ($env:FM_SHOTS) { $env:FM_SHOTS } else { Join-Path $env:TEMP 'fm-shots' }
New-Item -ItemType Directory -Force $dir | Out-Null
$shot = Join-Path $PSScriptRoot 'shot.ps1'
. (Join-Path $PSScriptRoot '..\uae-input.ps1')

function Shot([string]$Name) { & $shot -Out (Join-Path $dir "$Name.png") }
function Corner { Move-Pointer UP 2500 -Fast; Move-Pointer LEFT 2500 -Fast }
# Give the file manager the focus back: click empty tree space. Not while a
# dialog is open (the dialog's loop does not read the main window).
function FocusFM { Ensure-Capture; Corner; Step-Pointer DOWN 11 -Fast; Click-Amiga; Start-Sleep 1 }

# Kill and restart WinUAE with a config, wait for the boot floppy to start
# the file manager (stock speed: ~55 s).
function Start-Uae([string]$Config = 'A500-512K.uae', [int]$Wait = 55) {
  # Only ever close WinUAE windows running one of OUR test configs (in
  # amiga\winuae). Any other WinUAE is the user's own session - possibly on
  # the same hard disk image - so refuse to start rather than kill it.
  $ours = Get-ChildItem 'C:\RetroDev\projects\amiga\winuae\*.uae' | ForEach-Object { $_.Name }
  foreach ($p in @(Get-Process winuae64 -ErrorAction SilentlyContinue)) {
    $mine = $false
    foreach ($n in $ours) { if ($p.MainWindowTitle.Contains("[$n]")) { $mine = $true } }
    if (-not $mine) { throw "Another WinUAE is running ('$($p.MainWindowTitle)'): the user's session - not starting a test." }
    Stop-Process -Id $p.Id -Force
  }
  Start-Sleep 2
  Start-Process 'C:\Program Files\WinUAE\winuae64.exe' -ArgumentList "C:\RetroDev\projects\amiga\winuae\$Config"
  Start-Sleep $Wait
}

# Quit the auto-started file manager, make the WB1.3 disk in DF1: provide
# C: (Run), LIBS: (icon.library) and SYS: (Utilities/More, Prefs), restart.
function Setup-K13 {
  Ensure-Capture
  Move-Pointer RIGHT 400 -Fast; Move-Pointer LEFT 400 -Fast
  Send-Keys 'APPS+q'; Start-Sleep 3
  foreach ($c in 'df1:c/assign C: df1:c', 'assign LIBS: df1:libs', 'assign SYS: df1:') {
    Send-Text $c; Send-Keys RETURN; Start-Sleep 4
  }
  Send-Text 'filemanager.exe'; Send-Keys RETURN; Start-Sleep 20
  Ensure-Capture
}
