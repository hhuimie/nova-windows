[CmdletBinding()]
param(
    [string]$BaseInstaller = '',
    [string]$SevenZip = "$env:ProgramFiles/7-Zip/7z.exe"
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$repo = (Resolve-Path "$PSScriptRoot/../..").Path
if (!$env:NOVA_ROOT) { throw 'Set NOVA_ROOT to the directory containing nova-windows and nova-macos' }
$logs = Join-Path $env:NOVA_ROOT 'logs'
New-Item -ItemType Directory -Force $logs | Out-Null
Start-Transcript -Path "$logs/prepare-data.log" -Force
try {
    $url = 'https://github.com/nova-ime/nova-windows/releases/download/v1.0.5.5/Nova-1.0.5.5-installer.exe'
    $expectedHash = 'a033aeab654f9dfddfb2ebe20b62a828ec4a8b8669943a1686f377d79202c66f'
    if (!$BaseInstaller) {
        $BaseInstaller = Join-Path $env:NOVA_ROOT 'dl/Nova-1.0.5.5-installer.exe'
        New-Item -ItemType Directory -Force (Split-Path $BaseInstaller) | Out-Null
        if (!(Test-Path -LiteralPath $BaseInstaller)) {
            & curl.exe --fail --location --retry 3 --output $BaseInstaller $url
            if ($LASTEXITCODE -ne 0) { throw 'Official data carrier download failed' }
        }
    }
    if ((Get-FileHash -LiteralPath $BaseInstaller -Algorithm SHA256).Hash.ToLowerInvariant() -ne $expectedHash) {
        throw 'Official installer SHA256 mismatch; refusing extraction'
    }
    if (!(Test-Path -LiteralPath $SevenZip -PathType Leaf)) { throw "7-Zip not found: $SevenZip" }
    & $SevenZip l -slt $BaseInstaller | Set-Content -Encoding utf8 "$logs/base-installer-inventory.txt"
    if ($LASTEXITCODE -ne 0) { throw 'Could not inventory official installer' }
    # NSIS stores data as a top-level tree. Extract only that tree, never its executables.
    $staging = Join-Path $env:NOVA_ROOT 'static-release-data'
    $data = Join-Path $repo 'output/nova-data'
    if ((Test-Path -LiteralPath $staging) -or (Test-Path -LiteralPath $data)) {
        throw 'Data staging/output already exists; use a fresh build directory'
    }
    & $SevenZip x -y -bd "-o$staging" $BaseInstaller 'data/*'
    if ($LASTEXITCODE -ne 0) { throw 'Static data extraction failed' }
    if (!(Test-Path -LiteralPath "$staging/data" -PathType Container)) { throw 'Official installer has no data tree' }
    Move-Item -LiteralPath "$staging/data" -Destination $data
    # Fix the Win32 AUX device basename; this step never changes the model or dictionaries.
    & python -I "$PSScriptRoot/normalize_data.py" $data
    if ($LASTEXITCODE -ne 0) { throw 'Static data normalization failed' }
    & python -I "$PSScriptRoot/patch_letter_focus.py" $data
    if ($LASTEXITCODE -ne 0) { throw 'Syllable-start focus patch failed' }
    Copy-Item -LiteralPath "$repo/nova/help.html" -Destination "$data/help.html" -Force
    $required = @(
        'nova.schema.yaml', 'weasel.yaml', 'lua/nova_quanpin.lua',
        'build/nova_wx.table.bin', 'build/nova.prism.bin',
        'nova_aux/nova_wx.base.txt', 'nova_lm/gpt2.gguf', 'nova_lm/charmap.tsv',
        'plugins/zrm/keys.tsv', 'plugins/flypy/keys.tsv',
        'plugins/mspy/keys.tsv', 'plugins/sogou/keys.tsv',
        'plugins/aux-zrm/_aux.tsv', 'plugins/aux-flypy/_aux.tsv', 'plugins/aux-moqi/_aux.tsv'
    )
    foreach ($relative in $required) {
        $file = Get-Item -LiteralPath (Join-Path $data $relative)
        if ($file.PSIsContainer -or $file.Length -eq 0) { throw "Missing/empty static data: $relative" }
    }
    if (!(Select-String -LiteralPath "$data/lua/nova_quanpin.lua" -Pattern 'nova_layout' -Quiet)) {
        throw 'Data Lua does not support the Nova plugin layout protocol'
    }
    foreach ($item in Get-ChildItem -LiteralPath $data -Recurse -Force) {
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Data contains a link: $($item.FullName)" }
        if ($item.Name -match '^(?i:CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:[.]|$)') { throw "Reserved Win32 data path: $($item.FullName)" }
        if (!$item.PSIsContainer -and $item.Extension -match '^(?i:[.]exe|[.]dll|[.]bat|[.]cmd|[.]ps1)$') {
            throw "Unexpected executable in static data: $($item.FullName)"
        }
    }
    [ordered]@{
        release = 'nova-ime/nova-windows v1.0.5.5'
        url = $url
        sha256 = $expectedHash
        extraction = '7z: data/* only; installer never executed'
        modifications = @('Win32 AUX filename normalization', 'scheme-aware caret focus lifecycle and focused-Space selection in Lua', 'help.html from current fork checkout')
    } | ConvertTo-Json | Set-Content -Encoding utf8 "$logs/data-source.json"
    Write-Host 'Static Nova data verified; all model, Lua, precompiled dictionary and plugin content came from one release.'
} finally {
    Stop-Transcript
}
