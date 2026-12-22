# Task 6.2 verification on KS1.3 (A500-512K.uae), stock speed, hands-off:
# deflated entries extract (one entry, whole archive) with progress; CRC
# and size checks reject damaged data and leave no partial files.
# Needs the floppy from make-adf.ps1 with ZipTest (make-test-zips.py).
# Restarts WinUAE. Typing starts ~60 s after launch and runs ~10 minutes.
# Afterwards compare the extracted bytes with check-extract.py.
. (Join-Path $PSScriptRoot 'common.ps1')

Start-Uae
Ensure-Capture
Move-Pointer RIGHT 400 -Fast; Move-Pointer LEFT 400 -Fast
Send-Keys 'APPS+3'; Start-Sleep 2
Send-Keys DOWN; Start-Sleep 15             # FILEMANAGER:
Send-Keys RIGHT; Start-Sleep 10
for ($i = 0; $i -lt 3; $i++) { Send-Keys DOWN; Start-Sleep 7 }
Start-Sleep 10                             # ZipTest
Send-Keys RIGHT; Start-Sleep 25
Send-Keys 'APPS+n'; Start-Sleep 4          # New Drawer "Out"
Send-Keys 'APPS+x'; Send-Text 'Out'; Send-Keys RETURN; Start-Sleep 25
# Tree under ZipTest: amiga comment corrupt crcbad deflate dos Folder
# inflbad many mixed notzip Out
for ($i = 0; $i -lt 5; $i++) { Send-Keys DOWN; Start-Sleep 8 }
Start-Sleep 20                             # deflate.zip
Shot 't62_1_deflate'

# One entry (dynamic.txt, 40000 bytes) -> Out, with the progress dialog.
Send-Keys TAB; Start-Sleep 1
Send-Keys DOWN; Start-Sleep 2
Send-Keys 'APPS+t'; Start-Sleep 2          # Copy To: the tree picks
for ($i = 0; $i -lt 7; $i++) { Send-Keys DOWN; Start-Sleep 1 }
Send-Keys RETURN; Start-Sleep 4
Shot 't62_2_progress'
Start-Sleep 50
Shot 't62_3_single'                        # "Copied 1 of 1"

# Whole archive (Select All, incl. sub/) -> ZipTest.
Send-Keys 'APPS+a'; Start-Sleep 2
Send-Keys 'APPS+t'; Start-Sleep 2
for ($i = 0; $i -lt 5; $i++) { Send-Keys UP; Start-Sleep 1 }
Send-Keys RETURN; Start-Sleep 125
Shot 't62_4_all'                           # "Copied 6 of 6"

# Damaged: wrong CRC, then corrupt compressed data -> ZipTest/sub.
Send-Keys UP; Start-Sleep 20               # crcbad.zip
Send-Keys 'APPS+a'; Start-Sleep 2
Send-Keys 'APPS+t'; Start-Sleep 2
for ($i = 0; $i -lt 8; $i++) { Send-Keys DOWN; Start-Sleep 1 }
Send-Keys RETURN; Start-Sleep 50
Shot 't62_5_crcbad'                        # "Copied 0 of 1 - damaged archive"
for ($i = 0; $i -lt 4; $i++) { Send-Keys DOWN; Start-Sleep 8 }
Start-Sleep 15                             # inflbad.zip
Send-Keys 'APPS+a'; Start-Sleep 2
Send-Keys 'APPS+t'; Start-Sleep 2
for ($i = 0; $i -lt 4; $i++) { Send-Keys DOWN; Start-Sleep 1 }
Send-Keys RETURN; Start-Sleep 40
Shot 't62_6_inflbad'                       # "Copied 0 of 1 - damaged archive"
"done - now run: python -I check-extract.py"
