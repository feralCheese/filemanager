# Builds tools\wbrun\wbrun (test aid, see wbrun.s) and copies it to out\.
$ext = "C:\Users\fergu\.vscode\extensions\bartmanabyss.amiga-debug-1.8.2\bin\win32"
$env:PATH = "$ext;$ext\opt\bin;$env:PATH"
Push-Location $PSScriptRoot
try {
    & m68k-amiga-elf-as -m68000 -o wbrun.o wbrun.s; if ($LASTEXITCODE) { throw 'as failed' }
    & m68k-amiga-elf-ld -Ttext=0 --emit-relocs -o wbrun.elf wbrun.o; if ($LASTEXITCODE) { throw 'ld failed' }
    & elf2hunk wbrun.elf wbrun 2>&1 | Out-Null
    Copy-Item wbrun ..\..\out\wbrun -Force
    "OK: wbrun $((Get-Item wbrun).Length) bytes -> out\wbrun"
} finally { Pop-Location }
