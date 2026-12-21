# Pulls default.xex, shader.arc and shader_lt.arc out of an Xbox 360 disc image (XDVDFS)
# into MarathonRecompLib/private. Same layout walk as MarathonRecomp/install/iso_file_system.cpp.
# Usage: powershell -File tools/extract_xiso_files.ps1 "path\to\game.iso"
#        powershell -File tools/extract_xiso_files.ps1 "path\to\game.iso" -OutDir "E:\switch\MarathonRecomp\game"
#        (-OutDir: extract the whole disc, e.g. straight to the Switch SD card)
param([Parameter(Mandatory)][string]$Iso, [string]$OutDir)

$ErrorActionPreference = 'Stop'
$out = Join-Path $PSScriptRoot '..\MarathonRecompLib\private'
$wanted = @{ 'default.xex' = 'default.xex'; 'xenon/archives/shader.arc' = 'shader.arc'; 'xenon/archives/shader_lt.arc' = 'shader_lt.arc' }
$S = 2048

$fs = [IO.File]::OpenRead($Iso)
$br = New-Object IO.BinaryReader($fs)
function Read-At([long]$off, [int]$n) { $fs.Position = $off; ,$br.ReadBytes($n) }

$game = $null
foreach ($o in 0x0, 0xFB20, 0x20600, 0x2080000, 0xFD90000) {
    if ([Text.Encoding]::ASCII.GetString((Read-At ($o + 32 * $S) 20)) -eq 'MICROSOFT*XBOX*MEDIA') { $game = [long]$o; break }
}
if ($null -eq $game) { throw 'Not an Xbox 360 XDVDFS image' }

$root = Read-At ($game + 32 * $S + 20) 8
$stack = New-Object Collections.Stack
$stack.Push([pscustomobject]@{ b = ''; n = [long](($game + [BitConverter]::ToUInt32($root, 0) * $S)); e = 0 })
$found = 0
while ($stack.Count -gt 0) {
    $t = $stack.Pop(); $base = $t.b; $node = $t.n; $entry = $t.e
    $h = Read-At ($node + $entry) 14
    $l = [BitConverter]::ToUInt16($h, 0); $r = [BitConverter]::ToUInt16($h, 2)
    if ($l -eq 0xFFFF) { continue }
    $sector = [BitConverter]::ToUInt32($h, 4); $len = [BitConverter]::ToUInt32($h, 8)
    $name = [Text.Encoding]::ASCII.GetString((Read-At ($node + $entry + 14) $h[13]))
    if ($l) { $stack.Push([pscustomobject]@{ b = $base; n = [long]($node); e = $l * 4 }) }
    if ($r) { $stack.Push([pscustomobject]@{ b = $base; n = [long]($node); e = $r * 4 }) }
    $path = ($base + $name).ToLower()
    if ($h[12] -band 0x10) { if ($len) { $stack.Push([pscustomobject]@{ b = "$path/"; n = [long](($game + $sector * $S)); e = 0 }) }; continue }
    if ($OutDir) {
        $dst = Join-Path $OutDir (($base + $name) -replace '/', '\')
        [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($dst))
    } elseif ($wanted.ContainsKey($path)) { $dst = Join-Path $out $wanted[$path] } else { continue }
    $w = [IO.File]::Create($dst); $fs.Position = $game + [long]$sector * $S
    $buf = New-Object byte[] (1MB); $left = [long]$len
    while ($left -gt 0) { $n = $fs.Read($buf, 0, [Math]::Min($buf.Length, $left)); $w.Write($buf, 0, $n); $left -= $n }
    $w.Close(); $found++
    if (-not $OutDir -or $found % 200 -eq 0) { Write-Host "$path -> $dst ($len bytes)" }
}
$fs.Close()
if (-not $OutDir -and $found -ne $wanted.Count) { throw "Found $found of $($wanted.Count) files" }
