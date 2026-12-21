# Copies the game's screenshots (console clock says January 2025) that aren't in $Out yet.
param([string]$Out)
New-Item -ItemType Directory -Force $Out | Out-Null
$have = Get-ChildItem $Out | % BaseName
$shell = New-Object -ComObject Shell.Application
$dev = $shell.NameSpace(17).Items() | ? Name -eq 'Switch'
if (-not $dev) { 'NO SWITCH'; exit 1 }
$sd = $dev.GetFolder.Items() | ? { $_.Name -like '*SD Card' }
function Find-Album($f, $depth) { foreach ($i in $f.Items()) { if (-not $i.IsFolder) { continue }; if ($i.Name -eq 'Album') { $i } elseif ($depth -gt 0) { Find-Album $i.GetFolder ($depth - 1) } } }
$album = @(Find-Album ($sd.GetFolder.ParseName('emuMMC').GetFolder) 3)[0]
$album.GetFolder.Items() | ? Name -eq '2025' | % { $_.GetFolder.Items() } | ? Name -eq '01' | % { $_.GetFolder.Items() } | % { $_.GetFolder.Items() } |
    ? { ($_.Name -replace '\.jpg$', '') -notin $have } | % { $_.Name; $shell.NameSpace($Out).CopyHere($_, 20) }
Start-Sleep 5
