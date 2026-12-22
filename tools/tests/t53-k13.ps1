# Task 5.3 verification on KS1.3 (A500-512K.uae), stock speed, hands-off.
# Restarts WinUAE. Typing starts ~60 s after launch and runs ~8 minutes.
# Screenshots: $env:FM_SHOTS (default %TEMP%\fm-shots), t53k13_*.png.
# Row numbers assume the WB1.3 disk in DF1: (test-df1-wb13.adf), sorted by
# name with drawers first.
. (Join-Path $PSScriptRoot 'common.ps1')
function Tree-Steps([string]$Key, [int]$N) { for ($i = 0; $i -lt $N; $i++) { Send-Keys $Key; Start-Sleep 7 } }

Start-Uae
Setup-K13                                  # C:, LIBS:, SYS: from DF1:
Send-Keys 'APPS+3'; Start-Sleep 2          # details view
Send-Keys DOWN 2; Start-Sleep 30           # tree: Workbench1.3:
Send-Keys RIGHT; Start-Sleep 6             # expand
Tree-Steps DOWN 9; Start-Sleep 10          # single steps to s
Shot 't53k13_1_s'

# Open With prompt (no icon), right button must not freeze, Esc cancels and
# the main window gets the keyboard back without a click.
Send-Keys TAB; Start-Sleep 1
Send-Keys RETURN; Start-Sleep 12           # selects CLI-Startup + opens
Click-Amiga -Right; Start-Sleep 3
Shot 't53k13_2_prompt'
Send-Keys ESC; Start-Sleep 3
Send-Keys DOWN; Start-Sleep 2              # -> DPAT selected
Shot 't53k13_3_esc_down'

# A typed command runs on the file.
Send-Keys RETURN; Start-Sleep 12
Send-Keys 'APPS+x'; Send-Text 'Workbench1.3:Utilities/More'; Start-Sleep 1
Send-Keys RETURN; Start-Sleep 25
Shot 't53k13_4_more'                       # More shows s/DPAT
Send-Keys q; Start-Sleep 4
FocusFM

# Icons: Disk.info (WBDISK) reopens the root, Utilities.info (WBDRAWER)
# opens the drawer, Prefs/Pointer.info (WBPROJECT, no data file) starts
# its default tool SYS:Prefs/Preferences.
Send-Keys LEFT; Start-Sleep 30             # tree: back to Workbench1.3:
Send-Keys TAB; Start-Sleep 1
Send-Keys DOWN 14; Start-Sleep 2           # Disk.info
Send-Keys RETURN; Start-Sleep 30
Shot 't53k13_5_disk'                       # root, "Nothing selected"
Send-Keys DOWN 23; Start-Sleep 2           # Utilities.info
Send-Keys RETURN; Start-Sleep 35
Shot 't53k13_6_utilities'                  # Utilities, tree follows
Send-Keys TAB; Start-Sleep 1
Tree-Steps UP 5; Start-Sleep 10            # Utilities -> Prefs
Send-Keys TAB; Start-Sleep 1
Send-Keys DOWN 3; Start-Sleep 2            # Pointer.info
Send-Keys RETURN; Start-Sleep 40
Shot 't53k13_7_preferences'                # Preferences V1.3 window
"done"
