# Computer root: hardware properties card, rename, persistence, tree menu.
# Restarts WinUAE; typing starts ~60 s after launch, runs ~2.5 minutes.
# The rename writes FileManager.prefs onto the boot floppy (S: when there is
# no ENVARC:); make-adf.ps1 recreates the floppies clean.
#   .\t-computer.ps1 -Config A500-512K.uae -Tag c13
#   .\t-computer.ps1 -Config A1200-KS32.uae -Tag c32
#   .\t-computer.ps1 -Config FM-A4000-060.uae -Tag c060
# Expected (shots in $env:FM_SHOTS, default %TEMP%\fm-shots):
#   <tag>_1_card: Name Computer; chipset + PAL; Kickstart; CPU @ MHz; FPU;
#     MMU; chip / slow / fast RAM matching the config.
#   <tag>_2_renamed: tree root and status line show the new name.
#   <tag>_3_restart: after Quit and a new start the name is still there.
#   <tag>_4_treemenu: right-click on the root: Rename..., Properties...
#   <tag>_5_treeprops: the same card as _1 with the new name.
param([string]$Config = 'A500-512K.uae', [string]$Tag = 'c13',
      [string]$Name = 'My Amiga')
. (Join-Path $PSScriptRoot 'common.ps1')

Start-Uae -Config $Config
Ensure-Capture
Move-Pointer RIGHT 400 -Fast; Move-Pointer LEFT 400 -Fast
Send-Keys 'APPS+s'; Start-Sleep 6           # Computer is selected at start
Shot "${Tag}_1_card"
Send-Keys ESC; Start-Sleep 3
Send-Keys 'APPS+r'; Start-Sleep 4
Send-Keys 'APPS+x'; Start-Sleep 1           # clear the string gadget
Send-Text $Name; Send-Keys RETURN; Start-Sleep 8
Shot "${Tag}_2_renamed"
Send-Keys 'APPS+q'; Start-Sleep 6
Send-Text 'filemanager.exe'; Send-Keys RETURN; Start-Sleep 30
Shot "${Tag}_3_restart"
# Right-click the root row (first tree row, left of the pane).
# Keyboard-mouse steps are larger on the KS3.x configs' screen.
$down = if ($Config -match 'KS3|060') { 12 } else { 28 }
Corner; Step-Pointer RIGHT 1 -Fast; Step-Pointer DOWN 1 -Fast; Step-Pointer DOWN $down
Click-Amiga -Right; Start-Sleep 3
Shot "${Tag}_4_treemenu"
Send-Keys UP; Send-Keys RETURN; Start-Sleep 8  # the last item: Properties
Shot "${Tag}_5_treeprops"
Send-Keys ESC; Start-Sleep 3
"done"
