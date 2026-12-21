# -Build: another build folder under out/build, e.g. switch-Release-exactvmsum for an A/B comparison.
param([string]$Build = 'switch-Release')
$src = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot "..\..\out\build\$Build\MarathonRecomp\MarathonRecomp.nro"))
$sh = New-Object -ComObject Shell.Application
$sw = $sh.NameSpace(17).Items() | ? Name -eq 'Switch'
if (-not $sw) { 'NO SWITCH'; exit 1 }
$sd = $sw.GetFolder.Items() | ? { $_.Name -like '*SD*' }
$mr = $sd.GetFolder.ParseName('switch').GetFolder.ParseName('MarathonRecomp').GetFolder
function Get-Nro { $mr.Items() | ? { $_.Name -eq 'MarathonRecomp' -and -not $_.IsFolder } }
$old = Get-Nro
if ($old) { $old.InvokeVerb('delete'); Start-Sleep 3 }
$mr.CopyHere($src, 16+4+1024)
$want = (Get-Item $src).Length
# Over MTP FolderItem.Size reads 0; System.Size is the real one.
for ($i = 0; $i -lt 180; $i++) {
    Start-Sleep 3
    $n = Get-Nro
    if ($n -and [int64]$n.ExtendedProperty('System.Size') -eq $want) { break }
}
if ($i -eq 180) { "timeout"; exit 1 }
"uploaded $want bytes"

# Same size proves little (the NRO is padded): copy it back and compare hashes.
$chk = Join-Path ([IO.Path]::GetTempPath()) ("nro_check_" + [guid]::NewGuid())
New-Item -ItemType Directory $chk | Out-Null
$sh.NameSpace($chk).CopyHere($n, 16+4+1024)
for ($i = 0; $i -lt 60; $i++) { Start-Sleep 2; $f = Get-ChildItem $chk -File; if ($f -and $f.Length -eq $want) { break } }
if ((Get-FileHash $f.FullName).Hash -eq (Get-FileHash $src).Hash) { "hash OK" } else { "HASH MISMATCH"; exit 1 }
