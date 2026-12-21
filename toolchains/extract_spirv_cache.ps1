# Extracts every SPIR-V module from shader_cache.cpp into <OutDir>/<hash>.<index>.spv (needs zstd on PATH)
param([string]$Cpp="D:\MarathonRecomp\out\build\host-tools\gen\shader_out\shader_cache.cpp",[string]$OutDir="D:\MarathonRecomp\out\shader-proto\spv")
$t = [IO.File]::ReadAllText($Cpp)
$m = [regex]::Match($t,'g_compressedSpirvCache\[\]\s*=\s*\{([^}]*)\}')
$b = [byte[]]($m.Groups[1].Value -split ',' | ? {$_.Trim()} | % {[byte]$_.Trim()})
New-Item -ItemType Directory -Force $OutDir | Out-Null
[IO.File]::WriteAllBytes("$OutDir\cache.zst",$b)
zstd -d -f -q "$OutDir\cache.zst" -o "$OutDir\cache.bin"
$raw=[IO.File]::ReadAllBytes("$OutDir\cache.bin"); $i=0
foreach($e in [regex]::Matches($t,'\{ (0x[0-9A-F]+), (\d+), (\d+), (\d+), (\d+), \d+, \d+, (\d+), "([^"]*)" \}')){
  $g=$e.Groups; $off=[int]$g[4].Value; $sz=[int]$g[5].Value
  $n="{0:D3}_{1}" -f $i,([IO.Path]::GetFileNameWithoutExtension($g[7].Value))
  $o=New-Object byte[] $sz; [Array]::Copy($raw,$off,$o,0,$sz); [IO.File]::WriteAllBytes("$OutDir\$n.spv",$o); $i++ }
"$i modules, raw=$($raw.Length)"
