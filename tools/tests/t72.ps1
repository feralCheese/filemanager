# Task 7.2 smoke pass, the same on each CPU target's config:
# browse -> ZIP extract -> copy -> attribute.
#   .\t72.ps1 -Config A500-512K.uae     -Tag c000   (68000 build, KS1.3)
#   .\t72.ps1 -Config FM-A500-030.uae   -Tag c030   (68030 build, KS1.3)
#   .\t72.ps1 -Config FM-A4000-060.uae  -Tag c060   (68060 build, KS3.2)
# Restarts WinUAE; typing starts ~60 s after launch and runs ~5 minutes.
# Then on the host: python -I check-smoke.py <the config's floppy0 ADF>.
param([string]$Config = 'A500-512K.uae', [string]$Tag = 'c000')
. (Join-Path $PSScriptRoot 'common.ps1')
# KS3.x floppies (k3x, 060) have an extra Libs drawer above S.
$extra = if ($Config -match 'KS3|060') { 1 } else { 0 }

Start-Uae -Config $Config
Ensure-Capture
Move-Pointer RIGHT 400 -Fast; Move-Pointer LEFT 400 -Fast
Send-Keys 'APPS+3'; Start-Sleep 2

# Browse: a drawer, then an archive.
Send-Keys DOWN; Start-Sleep 20              # FILEMANAGER:
Send-Keys RIGHT; Start-Sleep 10
for ($i = 0; $i -lt 3 + $extra; $i++) { Send-Keys DOWN; Start-Sleep 8 }
Start-Sleep 10
Send-Keys RIGHT; Start-Sleep 25             # ZipTest, archives as nodes
Shot "${Tag}_1_ziptest"
for ($i = 0; $i -lt 5; $i++) { Send-Keys DOWN; Start-Sleep 8 }
Start-Sleep 20                              # deflate.zip
Shot "${Tag}_2_deflate"

# ZIP extract: dynamic.txt (40000 bytes, deflated) -> ZipTest.
Send-Keys TAB; Start-Sleep 1
Send-Keys DOWN; Start-Sleep 2
Send-Keys 'APPS+t'; Start-Sleep 2
for ($i = 0; $i -lt 5; $i++) { Send-Keys UP; Start-Sleep 1 }
Send-Keys RETURN; Start-Sleep 50
Shot "${Tag}_3_extracted"                   # "Copied 1 of 1"

# Copy: ZipTest/dynamic.txt -> FILEMANAGER: (AmigaDOS to AmigaDOS).
for ($i = 0; $i -lt 5; $i++) { Send-Keys UP; Start-Sleep 10 }
Start-Sleep 15                              # tree: ZipTest
Send-Keys TAB; Start-Sleep 1
Send-Keys DOWN 7; Start-Sleep 2             # dynamic.txt
Send-Keys 'APPS+t'; Start-Sleep 2
for ($i = 0; $i -lt 3 + $extra; $i++) { Send-Keys UP; Start-Sleep 1 }
Send-Keys RETURN; Start-Sleep 40
Shot "${Tag}_4_copied"                      # "Copied 1 of 1"

# Attribute: set s and p on ZipTest/dynamic.txt.
Send-Keys TAB; Start-Sleep 1
Send-Keys DOWN 7; Start-Sleep 2
Send-Keys 'APPS+i'; Start-Sleep 4
Send-Text 'sp'; Send-Keys RETURN; Start-Sleep 10
Shot "${Tag}_5_attrs"                       # "Changed 1 of 1", -sp-rw-d
"done"
