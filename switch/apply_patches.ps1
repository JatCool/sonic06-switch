# Applies the Switch port's changes to the submodules (run once after `git submodule update --init --recursive`).
# The patches were made against the submodule commits pinned by this repository.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
foreach ($p in @(
    @{ dir = 'tools/XenonRecomp'; patch = 'XenonRecomp.patch' },
    @{ dir = 'tools/XenosRecomp'; patch = 'XenosRecomp.patch' },
    @{ dir = 'MarathonRecompResources'; patch = 'MarathonRecompResources.patch' })) {
    $patch = Join-Path $PSScriptRoot "patches/$($p.patch)"
    Push-Location (Join-Path $root $p.dir)
    try {
        git apply --check $patch 2>$null
        if ($LASTEXITCODE -eq 0) { git apply $patch; "applied $($p.patch)" }
        else {
            git apply --reverse --check $patch 2>$null
            if ($LASTEXITCODE -eq 0) { "already applied $($p.patch)" } else { throw "$($p.patch) does not apply in $($p.dir)" }
        }
    } finally { Pop-Location }
}
