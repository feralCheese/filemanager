# Builds filemanager.exe for a CPU target and packs it onto boot floppies
# (winuae\*.adf) whose s:startup-sequence runs it.
#   .\tools\make-adf.ps1               68000 (stock A500): filemanager.adf
#                                      (KS1.3) + filemanager-k3x.adf (KS3.x)
#   .\tools\make-adf.ps1 -Cpu 68030    out\030\, filemanager-030.adf (KS1.3)
#   .\tools\make-adf.ps1 -Cpu 68060    out\060\, filemanager-060.adf (KS3.x)
#   .\tools\make-adf.ps1 -Cpu all      all of the above, plus two UAT
#                                      floppies for real hardware:
#                                      filemanager-uat.adf (68000) and
#                                      filemanager-uat-accel.adf (030+060)
#   ... -Report    test build: prints the volume list at startup and the
#                  pool/memory reports at exit (DEFS=-DFM_REPORT; t71/t73
#                  need it). Without it the program is silent on the CLI.
# Each CPU has its own object directory (obj\, obj\030, obj\060; with
# -Report obj\report, obj\030-report, ...) so builds never mix object files.
param([ValidateSet('68000', '68030', '68060', 'all')][string]$Cpu = '68000',
      [switch]$Report)
$ext  = "C:\Users\fergu\.vscode\extensions\bartmanabyss.amiga-debug-1.8.2\bin\win32"
$root = Split-Path $PSScriptRoot -Parent
$winuae = "C:\RetroDev\projects\amiga\winuae"

$env:PATH = "$ext;$ext\opt\bin;$env:PATH"
# Extra files on the floppies: tools\tests\adfdata (test data such as
# ZipTest\, from tools\tests\make-test-zips.py) on all of them; KS3.x
# floppies also get winuae\k3x-extra (Libs\ - KS3.2 keeps icon.library on
# disk; with a Libs drawer on the boot disk the 3.x bootstrap assigns LIBS:
# itself, while a 1.3 Assign of a NEW name is not seen by 3.x DOS).
$data = "$root\tools\tests\adfdata"
$k3x  = "$winuae\k3x-extra"
$targets = @{
    '68000' = @{ sub = '';    floppies = @(@{ name = 'filemanager.adf';     dirs = @($data) },
                                           @{ name = 'filemanager-k3x.adf'; dirs = @($data, $k3x) }) }
    '68030' = @{ sub = '030'; floppies = @(@{ name = 'filemanager-030.adf'; dirs = @($data) }) }
    '68060' = @{ sub = '060'; floppies = @(@{ name = 'filemanager-060.adf'; dirs = @($data, $k3x) }) }
}
$cpus = if ($Cpu -eq 'all') { @('68000', '68030', '68060') } else { @($Cpu) }

Push-Location $root
try {
    foreach ($c in $cpus) {
        $t = $targets[$c]
        $out = if ($t.sub) { "out\$($t.sub)" } else { 'out' }
        $obj = if ($t.sub) { "obj\$($t.sub)" } else { 'obj' }
        if ($Report) { $obj = if ($t.sub) { "obj\$($t.sub)-report" } else { 'obj\report' } }
        $mk = @("CPU=$c", "OBJDIR=$($obj -replace '\\', '/')",
                "program=$($out -replace '\\', '/')/filemanager")
        if ($Report) { $mk += 'DEFS=-DFM_REPORT' }
        New-Item -ItemType Directory -Force $out, $obj | Out-Null
        # Both variants link to the same out\ files, and make cannot tell
        # which one is there: always relink.
        Remove-Item -Force "$out\filemanager.elf" -ErrorAction SilentlyContinue
        # exe2adf/lto print on stderr; PS 5.1 turns that into error records
        # unless it is forced to plain output.
        & gnumake @mk 2>&1 | Out-String | Write-Host
        if ($LASTEXITCODE -ne 0) { throw "build failed ($c)" }
        # elf2hunk mishandles 32-bit PC-relative code relocations (see the
        # Makefile): refuse an executable that has any.
        $sect = ''; $bad = 0
        foreach ($l in (& m68k-amiga-elf-readelf -rW "$out\filemanager.elf")) {
            if ($l -match "Relocation section '([^']+)'") { $sect = $Matches[1] }
            elseif ($sect -eq '.rela.text' -and $l -match 'R_68K_PC32') { $bad++ }
        }
        if ($bad) { throw "$c build has $bad R_68K_PC32 code relocations: elf2hunk would corrupt them" }
        # AmigaDOS starts a program at the first byte of its code: that must
        # be _start (main.c), whose CPU check has to run before any 68020 code.
        $entry = & m68k-amiga-elf-nm "$out\filemanager.elf" | Where-Object { $_ -match ' T _start$' }
        if ($entry -notmatch '^0+ ') { throw "$c build: _start is not the first code ($entry)" }
        foreach ($v in $t.floppies) {
            # exe2adf -d copies a folder's contents to the floppy root, so
            # each floppy gets a staging folder under obj\.
            $stage = "$root\obj\adf-" + [IO.Path]::GetFileNameWithoutExtension($v.name)
            if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
            New-Item -ItemType Directory -Force $stage | Out-Null
            foreach ($d in $v.dirs) {
                if (Test-Path $d) { Copy-Item -Recurse -Force "$d\*" $stage }
            }
            $log = & "$ext\exe2adf.exe" -i "$root\$out\filemanager.exe" `
                -a "$winuae\$($v.name)" `
                -l "FILEMANAGER" -k -d $stage 2>&1 | Out-String
            Write-Host $log
            if ($LASTEXITCODE -ne 0 -or $log -match '\[ERROR\]') { throw "exe2adf ($($v.name)) failed" }
            Write-Host "OK: $($v.name) updated ($c)"
        }
    }
    # -Cpu all: two more floppies with every build, for tests on real
    # hardware (the -Ofast 030/060 builds are too big to share one disk
    # with the 68000 build):
    #   filemanager-uat.adf        boots the 68000 build (runs anywhere; a
    #                              1.3 boot disk has no If/FailAt to choose
    #                              by CPU)
    #   filemanager-uat-accel.adf  boots the 68020/030 build; the 040/060
    #                              build runs from the CLI as filemanager060
    # Each has a README.txt (tools\uat-readme.txt, tools\uat-accel-readme.txt)
    # saying which is which, and the small test archives.
    if ($Cpu -eq 'all') {
        function Make-Uat([string]$name, [string]$boot, [string]$readme, [hashtable]$extra, [string]$what) {
            $stage = "$root\obj\adf-" + [IO.Path]::GetFileNameWithoutExtension($name)
            if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
            New-Item -ItemType Directory -Force $stage | Out-Null
            foreach ($d in @($data, $k3x)) { if (Test-Path $d) { Copy-Item -Recurse -Force "$d\*" $stage } }
            # Only the small samples (under 3K) go on these disks; the
            # emulator floppies keep the full sets.
            Get-ChildItem -Recurse -File "$stage\ZipTest", "$stage\LhaTest" -ErrorAction SilentlyContinue |
                Where-Object { $_.Length -ge 3000 } | Remove-Item -Force
            foreach ($k in $extra.Keys) { Copy-Item $extra[$k] "$stage\$k" }
            $txt = (Get-Content -Raw "$root\tools\$readme") -replace "`r`n", "`n"
            [IO.File]::WriteAllText("$stage\README.txt", $txt, [Text.Encoding]::ASCII)
            $log = & "$ext\exe2adf.exe" -i $boot -a "$winuae\$name" -l "FILEMANAGER" -k -d $stage 2>&1 | Out-String
            Write-Host $log
            # exe2adf reports a full disk as "[ERROR] no free space" but exits 0.
            if ($LASTEXITCODE -ne 0 -or $log -match '\[ERROR\]') { throw "exe2adf ($name) failed - does everything fit?" }
            Write-Host "OK: $name updated ($what)"
        }
        Make-Uat 'filemanager-uat.adf' "$root\out\filemanager.exe" 'uat-readme.txt' @{} '68000 boot'
        Make-Uat 'filemanager-uat-accel.adf' "$root\out\030\filemanager.exe" 'uat-accel-readme.txt' `
            @{ 'filemanager060' = "$root\out\060\filemanager.exe" } '030 boot + 060'
    }
} finally {
    Pop-Location
}
