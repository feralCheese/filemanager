# Pointer aiming for the WinUAE tests: move the Amiga pointer to a spot
# seen in a screenshot, using only the keyboard mouse (Amiga+cursor keys),
# which works on every Kickstart. Dot-source it after common.ps1:
#
#   . (Join-Path $PSScriptRoot 'common.ps1')
#   . (Join-Path $PSScriptRoot 'aim.ps1')
#   Set-AimProfile k13               # step sizes etc. for the config used
#   Aim 345 172 | Out-Null           # pointer onto that icon
#   Key-Down 'LAMIGA'; Key-Down 'LALT' # left button held (right: RALT)
#   try { Aim 565 175 -Held | Out-Null; Shot 'mid_drag' }
#   finally { Key-Up 'LALT'; Key-Up 'LAMIGA'; Release-Modifiers }
#
# Coordinates are screenshot pixels (Shot output). Find-Ptr locates the
# pointer by colour - the first matching pixel from the top, i.e. near the
# arrow's tip. Aim moves that pixel, not the hot spot, onto the target:
# on the HD config the hot spot is about 6,8 px up and left of it, so aim
# a little lower and to the right of a small gadget.
#
# Steps: fast steps (Shift+Amiga+cursor, ~40-76 px) for distance, then
# slow ones (~0.5-2 px). Fast steps carry the Shift qualifier - in a drag
# that means "move" until Shift is released. With -Held (a mouse button
# held via Amiga+Alt) only the cursor keys are sent, so Amiga stays down.
#
# Things that go wrong:
# - another red thing on screen (a red icon) is taken for the pointer:
#   use a profile with an exact colour (Rgb), or exclude a rectangle with
#   $script:AimExcl = @(x0, y0, x1, y1);
# - the pointer is off the visible area: Corner first, then Aim;
# - after a failed Aim with -Held, release the button keys (try/finally).

Add-Type -AssemblyName System.Drawing

# Measured step sizes (screenshot px per key event), pointer colour and
# scan stride for each test config.
function Set-AimProfile([ValidateSet('k13', 'k3x', 'hd')][string]$Name) {
  switch ($Name) {
    # A500-512K / FM-A500-030 (KS1.3, 752x712 window)
    'k13' { $script:AimFX = 50; $script:AimFY = 37.5; $script:AimSX = 0.47; $script:AimSY = 0.47
            $script:AimStride = 1; $script:AimRgb = $null }
    # A1200-KS32 / FM-A4000-060 (KS3.x, 752x712 window)
    'k3x' { $script:AimFX = 40; $script:AimFY = 40; $script:AimSX = 1; $script:AimSY = 1.5
            $script:AimStride = 1; $script:AimRgb = $null }
    # FM-A500-K32-030HD (WB3.2, 1280x1024 window, its own pointer colours)
    'hd'  { $script:AimFX = 76; $script:AimFY = 76; $script:AimSX = 1.9; $script:AimSY = 1.9
            $script:AimStride = 2; $script:AimRgb = @(255, 66, 81) }
  }
  $script:AimExcl = $null
}

# The pointer in screenshot $Name: @(x, y) of its first red pixel, or $null.
# Without an exact colour (AimRgb) any strong red counts.
function Find-Ptr([string]$Name) {
  $b = [Drawing.Bitmap]::FromFile((Join-Path $dir "$Name.png"))
  try {
    $s = $script:AimStride; $ex = $script:AimExcl; $rgb = $script:AimRgb
    for ($y = 75; $y -lt [math]::Min($b.Height - 80, 1080); $y += $s) {
      for ($x = 0; $x -lt $b.Width; $x += $s) {
        if ($ex -and $x -ge $ex[0] -and $x -le $ex[2] -and $y -ge $ex[1] -and $y -le $ex[3]) { continue }
        $c = $b.GetPixel($x, $y)
        if ($rgb) {
          if ($c.R -eq $rgb[0] -and $c.G -eq $rgb[1] -and $c.B -eq $rgb[2]) { return @($x, $y) }
        } elseif ($c.R -gt 200 -and $c.G -lt 120 -and $c.B -lt 140) { return @($x, $y) }
      }
    }
  } finally { $b.Dispose() }
  return $null
}

# One kind of step, $N times. Held: only the cursor key (and Shift for
# fast), because Amiga is already down for the mouse button.
function Step-Aim([string]$Dir, [int]$N, [bool]$Fast, [bool]$Held) {
  if ($N -le 0) { return }
  if ($Held) { $c = if ($Fast) { "LSHIFT+$Dir" } else { $Dir }; Send-Keys $c $N }
  elseif ($Fast) { Step-Pointer $Dir $N -Fast } else { Step-Pointer $Dir $N }
}

# Move the pointer until its first red pixel is within $Tol px of
# (tx, ty): screenshot, step, repeat (up to 8 rounds). Returns where it
# ended; throws if it cannot get there.
function Aim([int]$tx, [int]$ty, [int]$Tol = 6, [switch]$Held) {
  if (-not $script:AimFX) { Set-AimProfile k13 }
  $p = $null
  for ($i = 0; $i -lt 8; $i++) {
    Shot 'aim' | Out-Null
    $p = Find-Ptr 'aim'
    if (-not $p) { throw 'pointer not found (off screen? try Corner first)' }
    $dx = $tx - $p[0]; $dy = $ty - $p[1]
    if ([math]::Abs($dx) -le $Tol -and [math]::Abs($dy) -le $Tol) { return $p }
    $fx = [math]::Truncate($dx / $script:AimFX); $fy = [math]::Truncate($dy / $script:AimFY)
    if ($fx -or $fy) {
      if ($fx -gt 0) { Step-Aim RIGHT $fx $true $Held } else { Step-Aim LEFT (-$fx) $true $Held }
      if ($fy -gt 0) { Step-Aim DOWN $fy $true $Held } else { Step-Aim UP (-$fy) $true $Held }
    } else {
      $sx = [math]::Round($dx / $script:AimSX); $sy = [math]::Round($dy / $script:AimSY)
      if ($sx -gt 0) { Step-Aim RIGHT $sx $false $Held } else { Step-Aim LEFT (-$sx) $false $Held }
      if ($sy -gt 0) { Step-Aim DOWN $sy $false $Held } else { Step-Aim UP (-$sy) $false $Held }
    }
    Start-Sleep -Milliseconds 400
  }
  throw "could not aim at $tx,$ty (pointer at $($p[0]),$($p[1]))"
}
