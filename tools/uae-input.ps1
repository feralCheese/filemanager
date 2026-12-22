# Drives the running WinUAE window with scancode-level SendInput so tests
# need no manual input. Dot-source it, then call Focus-Uae, Send-Text,
# Send-Keys, Move-Pointer, Click-Amiga.
#
# WinUAE reads raw scancodes, so everything is sent as scancodes (US layout,
# which matches the Amiga's default usa keymap). WinUAE has to be the
# foreground window while keys are sent: every key press checks that and
# aborts (Assert-UaeFront) rather than type into another window.
#
# Kickstart 1.3 keyboard mouse: Amiga + cursor keys move the pointer (with
# Shift for big steps); Left Amiga + Left Alt = left button, Left Amiga +
# Right Alt = right button.

Add-Type @"
using System; using System.Runtime.InteropServices;
public static class UaeIn {
  [StructLayout(LayoutKind.Sequential)] public struct KI { public ushort vk, scan; public uint flags, time; public IntPtr extra; }
  [StructLayout(LayoutKind.Explicit, Size=40)] public struct INPUT { [FieldOffset(0)] public uint type; [FieldOffset(8)] public KI ki; }
  [DllImport("user32.dll", SetLastError=true)] public static extern uint SendInput(uint n, INPUT[] i, int size);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte sc, uint f, UIntPtr e);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, IntPtr pid);
  [DllImport("user32.dll")] public static extern bool AttachThreadInput(uint a, uint b, bool attach);
  [DllImport("user32.dll")] public static extern bool BringWindowToTop(IntPtr h);
  [DllImport("kernel32.dll")] public static extern uint GetCurrentThreadId();
  public static bool Focus(IntPtr h) {
    IntPtr fg = GetForegroundWindow();
    if (fg == h) return true;
    uint me = GetCurrentThreadId(), other = GetWindowThreadProcessId(fg, IntPtr.Zero);
    bool att = other != 0 && other != me && AttachThreadInput(me, other, true);
    keybd_event(0x12, 0, 0, UIntPtr.Zero); keybd_event(0x12, 0, 2, UIntPtr.Zero);
    ShowWindow(h, 9); BringWindowToTop(h); SetForegroundWindow(h);
    if (att) AttachThreadInput(me, other, false);
    return GetForegroundWindow() == h;
  }
  public static void Key(ushort scan, bool ext, bool up) {
    var i = new INPUT[1];
    i[0].type = 1;
    i[0].ki.scan = scan;
    i[0].ki.flags = 0x0008u | (ext ? 0x0001u : 0u) | (up ? 0x0002u : 0u);
    SendInput(1, i, Marshal.SizeOf(typeof(INPUT)));
  }
}
"@

# name -> @(scancode, extended)
$script:Sc = @{
  'ESC'=@(0x01,$false); 'ENTER'=@(0x1C,$false); 'RETURN'=@(0x1C,$false); 'SPACE'=@(0x39,$false)
  'BACKSPACE'=@(0x0E,$false); 'TAB'=@(0x0F,$false)
  'LSHIFT'=@(0x2A,$false); 'LCTRL'=@(0x1D,$false)
  'LALT'=@(0x38,$false); 'RALT'=@(0x38,$true)
  'LAMIGA'=@(0x5B,$true); 'RAMIGA'=@(0x5C,$true); 'APPS'=@(0x5D,$true)
  'DELETE'=@(0x53,$true); 'CAPS'=@(0x3A,$false)
  'UP'=@(0x48,$true); 'DOWN'=@(0x50,$true); 'LEFT'=@(0x4B,$true); 'RIGHT'=@(0x4D,$true)
  # WinUAE's own shortcut keys (End + function key), see Eject-Floppy.
  'END'=@(0x4F,$true); 'F1'=@(0x3B,$false); 'F2'=@(0x3C,$false)
  'F3'=@(0x3D,$false); 'F4'=@(0x3E,$false)
}
$row = @{ '1234567890-='=0x02; 'qwertyuiop[]'=0x10; "asdfghjkl;'"=0x1E; 'zxcvbnm,./'=0x2C }
foreach ($k in $row.Keys) { for ($n = 0; $n -lt $k.Length; $n++) { $script:Sc[[string]$k[$n]] = @(($row[$k] + $n), $false) } }
$script:Shifted = @{ ':'=';'; '"'="'"; '_'='-'; '+'='='; '?'='/'; '>'='.'; '<'=','; '!'='1'; '#'='3'; '*'='8'; '('='9'; ')'='0' }

function Focus-Uae {
  $p = Get-Process winuae64 -ErrorAction Stop | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
  $script:UaeHwnd = $p.MainWindowHandle
  for ($i = 0; $i -lt 5; $i++) {
    if ([UaeIn]::Focus($script:UaeHwnd)) { Start-Sleep -Milliseconds 300; return }
    Start-Sleep -Milliseconds 300
  }
  throw "WinUAE did not come to the foreground"
}

# WinUAE only routes host input into the Amiga while it has captured the
# mouse (window title then ends with "...untraps mouse..."). The test config
# sets win32.active_capture_automatically=true so activation is enough; if
# the title still shows no capture, force a fresh activation by minimizing
# and restoring. Injected host mouse clicks do NOT trigger capture.
function Ensure-Capture {
  Focus-Uae
  for ($i = 0; $i -lt 3; $i++) {
    $t = (Get-Process winuae64 | Select-Object -First 1).MainWindowTitle
    if ($t -like '*untraps mouse*') { Release-Modifiers; return }
    [UaeIn]::ShowWindow($script:UaeHwnd, 6) | Out-Null   # SW_MINIMIZE
    Start-Sleep -Milliseconds 500
    [UaeIn]::ShowWindow($script:UaeHwnd, 9) | Out-Null   # SW_RESTORE
    Start-Sleep -Milliseconds 700
    Focus-Uae
  }
  $t = (Get-Process winuae64 | Select-Object -First 1).MainWindowTitle
  if ($t -notlike '*untraps mouse*') { throw "WinUAE did not capture input (title: $t)" }
  Release-Modifiers
}

# Send key-up for every modifier. A key-up lost around a capture change
# leaves the guest thinking e.g. Left Amiga is held, which turns every
# cursor key into pointer movement; this resets that state.
function Release-Modifiers {
  foreach ($k in 'LAMIGA','RAMIGA','LALT','RALT','LSHIFT','LCTRL') { Key-Up $k }
  Start-Sleep -Milliseconds 200
}

# Safety: never send a key unless WinUAE is the foreground window, so input
# can't leak into another app if focus changes mid-sequence.
function Assert-UaeFront {
  if (-not $script:UaeHwnd -or [UaeIn]::GetForegroundWindow() -ne $script:UaeHwnd) {
    throw "WinUAE lost the foreground; stopped sending input"
  }
}

function Key-Down([string]$n) { Assert-UaeFront; $k = $script:Sc[$n]; if (-not $k) { throw "unknown key name '$n'" }; [UaeIn]::Key([uint16]$k[0], $k[1], $false); Start-Sleep -Milliseconds 40 }
function Key-Up([string]$n)   { $k = $script:Sc[$n]; [UaeIn]::Key([uint16]$k[0], $k[1], $true);  Start-Sleep -Milliseconds 40 }

# Press a combo such as 'LAMIGA+LALT' or 'LSHIFT+LAMIGA+RIGHT', $Times times.
# HoldMs keeps the keys down that long (the pointer moves while held).
function Send-Keys([string]$Combo, [int]$Times = 1, [int]$HoldMs = 60) {
  $keys = $Combo.ToUpper() -split '\+'
  for ($t = 0; $t -lt $Times; $t++) {
    foreach ($k in $keys) { Key-Down $k }
    Start-Sleep -Milliseconds $HoldMs
    [array]::Reverse($keys); foreach ($k in $keys) { Key-Up $k }; [array]::Reverse($keys)
    Start-Sleep -Milliseconds 60
  }
}

# Disk changes through WinUAE's own shortcuts (WinUAE Readme.txt):
# Shift+End+F1..F4 ejects DF0..DF3, End+F1..F4 opens its file selector to
# insert an image (a Windows dialog: the path is typed with SendKeys,
# which follows the host keyboard layout).
function Eject-Floppy([int]$Drive) { Send-Keys ("LSHIFT+END+F" + ($Drive + 1)) }
function Insert-Floppy([int]$Drive, [string]$Path) {
  Send-Keys ("END+F" + ($Drive + 1))
  Start-Sleep 2
  Add-Type -AssemblyName System.Windows.Forms
  [System.Windows.Forms.SendKeys]::SendWait($Path)
  Start-Sleep -Milliseconds 400
  [System.Windows.Forms.SendKeys]::SendWait('{ENTER}')
  Start-Sleep 2
}

function Send-Text([string]$Text) {
  foreach ($ch in $Text.ToCharArray()) {
    $c = [string]$ch
    if ($c -eq ' ') { Send-Keys 'SPACE'; continue }
    if ($script:Shifted.ContainsKey($c)) { Send-Keys ('LSHIFT+' + $script:Shifted[$c]); continue }
    $l = $c.ToLower()
    if ($c -cne $l) { Send-Keys ('LSHIFT+' + $l) } else { Send-Keys $l }
  }
}

# Move the Amiga pointer with Amiga+cursor keys, holding for $HoldMs.
function Move-Pointer([ValidateSet('UP','DOWN','LEFT','RIGHT')][string]$Dir, [int]$HoldMs = 300, [string]$Amiga = 'LAMIGA', [switch]$Fast) {
  $c = "$Amiga+$Dir"; if ($Fast) { $c = "LSHIFT+$c" }
  Send-Keys $c 1 $HoldMs
}

# Move the pointer a whole number of steps: Intuition moves it once per key
# event, and holds shorter than the key-repeat delay give exactly one step,
# so stepping is the reliable way to aim. -Fast steps are ~55 px on the
# 640-wide Workbench screen. Start runs with some pointer motion: one run
# that began with a key press got no input into the guest at all.
function Step-Pointer([ValidateSet('UP','DOWN','LEFT','RIGHT')][string]$Dir, [int]$Count = 1, [switch]$Fast) {
  $c = "LAMIGA+$Dir"; if ($Fast) { $c = "LSHIFT+$c" }
  Send-Keys $c $Count
}

function Click-Amiga([switch]$Right) {
  if ($Right) { Send-Keys 'LAMIGA+RALT' } else { Send-Keys 'LAMIGA+LALT' }
}

# --- Direct host-mouse input -------------------------------------------------
# With the window captured (Ensure-Capture), WinUAE turns injected host mouse
# events into guest mouse events; client (0,0) is the Amiga screen's top-left
# and 1 client px = 1 Amiga px while the scale is 1:1. Used for smooth drags
# that keyboard-mouse stepping cannot do well.
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class UaeM {
  [StructLayout(LayoutKind.Sequential)] public struct PT { public int x, y; }
  [StructLayout(LayoutKind.Sequential)] public struct MI { public uint flags, time, dwD, dwE; public PT pt; }
  public struct RECT { public int L, T, Rt, B; }
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern uint SendInput(uint n, MI[] i, int size);
  [StructLayout(LayoutKind.Sequential)] public struct KI { public ushort vk; public ushort scan; public uint flags, time, dwE; }
  [DllImport("user32.dll")] public static extern uint SendInputK(uint n, KI[] i, int size);
  [DllImport("user32.dll", SetLastError = true)] public static extern uint MapVirtualKey(uint code, uint mapType);
  [DllImport("user32.dll")] public static extern short GetAsyncKeyState(int vk);
  public static void FixStuck() {
    int[] keys = { 0x10, 0x11, 0x12, 0xA0, 0xA1, 0xA2, 0xA3 };
    foreach (int k in keys) {
      if ((GetAsyncKeyState(k) & unchecked((short)0x8000)) != 0) {
        uint scan = MapVirtualKey((uint)k, 0);
        KI d = new KI(); d.vk = (ushort)k; d.scan = (ushort)(scan | 0x8000);
        KI u = new KI(); u.vk = (ushort)k; u.scan = (ushort)(scan | 0x8000); u.flags = 0x0002;
        KI[] a = new KI[] { d, u };
        SendInputK(2, a, Marshal.SizeOf(typeof(KI)));
      }
    }
  }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref PT p);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int cx, int cy, uint f);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  public const uint ABS = 0x8000, MOVE = 0x0001, DOWN = 0x0002, UP = 0x0004;
  public static IntPtr h = IntPtr.Zero; // bound by Init-Mouse
  public static int GuestX, GuestY, GuestW = 640, GuestH = 512; // guest screen origin+size
  public static double Scale = 1.0;     // host px per guest px
  // WinUAE does not implement absolute injected mouse events, so drive the
  // real host cursor: move it to the screen position of guest (gx, gy),
  // which WinUAE translates into a guest pointer move while captured.
  // ClientToScreen gives the exact origin of client (0,0) on screen; the
  // Amiga screen sits at a fixed spot inside the client (viewport centred
  // with black margins), measured once by Init-MouseExact.
  public static int[] ToScreen(int gx, int gy) {
    RECT w, c;
    GetWindowRect(h, out w); GetClientRect(h, out c);
    PT o; o.x = 0; o.y = 0;
    ClientToScreen(h, ref o);
    int sx = (int)Math.Round(o.x + (GuestX + gx) * Scale);
    int sy = (int)Math.Round(o.y + (GuestY + gy) * Scale);
    return new int[] { sx, sy };
  }
  public static void MoveTo(int gx, int gy) {
    int[] s = ToScreen(gx, gy);
    SetCursorPos(s[0], s[1]);
  }
  public static void Press() {
    MI m = new MI(); m.flags = DOWN; SendInput(1, new MI[] { m }, Marshal.SizeOf(typeof(MI)));
  }
  public static void Release() {
    MI m = new MI(); m.flags = UP; SendInput(1, new MI[] { m }, Marshal.SizeOf(typeof(MI)));
  }
}
"@
[UaeM]::SetProcessDPIAware() | Out-Null

# Bind to the captured window, measure the client origin and the guest
# scale (windowed mode may render the 640x512-ish screen scaled inside the
# client), then size the window so the guest viewport is a round number of
# guest pixels. Everything Mouse-* uses guest coordinates after this.
function Init-Mouse {
  [UaeM]::FixStuck()
  Focus-Uae
  $p = Get-Process winuae64 -ErrorAction Stop | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
  [UaeM]::h = $p.MainWindowHandle
  $cl = New-Object UaeM+RECT
  [UaeM]::GetClientRect([UaeM]::h, [ref]$cl) | Out-Null
  # Scale: windowed WinUAE renders the Amiga screen 1:1 by default; verify
  # by resizing +100px wide and comparing client growth (chrome is constant).
  $w1 = $cl.Rt; [UaeM]::SetWindowPos([UaeM]::h, [IntPtr]::Zero, 40, 40, $w1 + 100, 700, 0x0040) | Out-Null
  Start-Sleep -Milliseconds 400
  [UaeM]::GetClientRect([UaeM]::h, [ref]$cl) | Out-Null
  if (($cl.Rt - $w1) -ne 100) { [UaeM]::Scale = ($cl.Rt - $w1) / 100.0 } else { [UaeM]::Scale = 1.0 }
  if ([UaeM]::Scale -le 0 -or [UaeM]::Scale -gt 4) { [UaeM]::Scale = 1.0 }
  "scale=$([UaeM]::Scale) client=$($cl.Rt)x$($cl.B)"
}

# Guest pointer to guest px (gx, gy).
function Mouse-To([int]$gx, [int]$gy) { [UaeM]::MoveTo($gx, $gy) }

# Smooth drag: press, glide through intermediate points, release.
function Mouse-Drag([int]$x0, [int]$y0, [int]$x1, [int]$y1, [int]$Steps = 12, [int]$PauseMs = 60) {
  Mouse-To $x0 $y0; Start-Sleep -Milliseconds 150
  [UaeM]::Press(); Start-Sleep -Milliseconds 250
  for ($i = 1; $i -le $Steps; $i++) {
    $x = $x0 + [int](($x1 - $x0) * $i / $Steps)
    $y = $y0 + [int](($y1 - $y0) * $i / $Steps)
    Mouse-To $x $y; Start-Sleep -Milliseconds $PauseMs
  }
  Start-Sleep -Milliseconds 250
  [UaeM]::Release(); Start-Sleep -Milliseconds 200
}

function Mouse-Click([int]$gx, [int]$gy) {
  Mouse-To $gx $gy; Start-Sleep -Milliseconds 150
  [UaeM]::Press(); Start-Sleep -Milliseconds 80
  [UaeM]::Release(); Start-Sleep -Milliseconds 150
}
