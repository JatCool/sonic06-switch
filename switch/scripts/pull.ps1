param([string]$Name)
$base = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\out\logs'))  # runs land in out/logs/<Name> (ignored by git)
$dst = Join-Path $base $Name
New-Item -ItemType Directory -Force $dst | Out-Null
$sh = New-Object -ComObject Shell.Application
$sw = $sh.NameSpace(17).Items() | ? Name -eq 'Switch'
if (-not $sw) { 'NO SWITCH'; exit 1 }
$sd = $sw.GetFolder.Items() | ? { $_.Name -like '*SD*' }
$mr = $sd.GetFolder.ParseName('switch').GetFolder.ParseName('MarathonRecomp').GetFolder
$out = $sh.NameSpace($dst)
foreach ($it in $mr.Items()) { if ($it.Name -in 'boot','log','stderr','profile','hitches','diag','pgo') { $out.CopyHere($it, 16+4+1024) } }
# Crash reports already seen are listed in seen_crashes.txt; new ones are pulled and appended.
$seenFile = Join-Path $base 'seen_crashes.txt'
$cr = $sd.GetFolder.ParseName('atmosphere').GetFolder.ParseName('crash_reports').GetFolder
# First run: everything already there counts as seen.
if (-not (Test-Path $seenFile)) { $cr.Items() | % { $_.Name } | Set-Content $seenFile }
$seen = Get-Content $seenFile
foreach ($it in $cr.Items()) {
    if ($it.Name -notin $seen) { "new crash: $($it.Name)"; $out.CopyHere($it, 16+4+1024); Add-Content $seenFile $it.Name }
}
Start-Sleep 4




