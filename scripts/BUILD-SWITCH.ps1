# BUILD-SWITCH.ps1 -- builds PhantomHourglass.nro and/or SpiritTracks.nro for Nintendo Switch
# using host ntr-recomp + Docker devkitA64.
# Examples:
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\BUILD-SWITCH.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\BUILD-SWITCH.ps1 -Game ph -DeployEden -DeployRyujinx
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\BUILD-SWITCH.ps1 -Game st -Rom "D:\Roms\Nintendo DS\Zelda-Spirit-BR.nds" -DeployEden -DeployRyujinx
[CmdletBinding()]
param(
    [ValidateSet('ph', 'st', 'all')]
    [string] $Game = 'all',
    [string] $Rom = '',
    [string] $PhRom = '',
    [string] $StRom = '',
    [string] $OutBase = 'E:\Repositorios\games\Switch',
    [switch] $Clean,
    [switch] $DeployEden,
    [switch] $DeployRyujinx
)

$ErrorActionPreference = 'Stop'
$Repo = Split-Path -Parent $PSScriptRoot

function Write-Step([string] $Text) {
    Write-Host "$(Get-Date -Format 'HH:mm:ss') [switch] $Text" -ForegroundColor Cyan
}

function Fail([string] $Text) {
    Write-Host "ERROR: $Text" -ForegroundColor Red
    exit 1
}

function Import-MsvcEnv {
    if ((Get-Command clang-cl -ErrorAction SilentlyContinue) -and $env:LIB -and ($env:LIB -like '*Windows Kits*')) {
        return
    }
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) { Fail "vswhere.exe not found at $vswhere" }
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { Fail 'Visual Studio Build Tools (VC.Tools.x86.x64) not found' }
    $vcvars = Join-Path "$vs".Trim() 'VC\Auxiliary\Build\vcvars64.bat'
    if (-not (Test-Path $vcvars)) { Fail "vcvars64.bat not found at $vcvars" }
    Write-Step "Loading MSVC environment ($vcvars)..."
    cmd /c "`"$vcvars`" >nul 2>&1 && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($matches[1])" -Value $matches[2] }
    }
    foreach ($dir in 'C:\Program Files\LLVM\bin', 'C:\Program Files\CMake\bin') {
        if ((Test-Path $dir) -and ($env:PATH -notlike "*$dir*")) { $env:PATH = "$dir;$env:PATH" }
    }
    foreach ($tool in 'cmake', 'ninja', 'clang-cl', 'lld-link') {
        if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) { Fail "$tool not found on PATH" }
    }
}

function Resolve-GameRom([string] $GameDir, [string] $ExplicitRom, [object] $Meta) {
    if ($ExplicitRom) {
        if (-not (Test-Path -LiteralPath $ExplicitRom)) { Fail "ROM not found: $ExplicitRom" }
        return (Resolve-Path -LiteralPath $ExplicitRom).Path
    }
    $searchDirs = @(
        'D:\Roms\Nintendo DS',
        (Join-Path (Split-Path -Parent $Repo) 'roms'),
        (Join-Path $Repo 'roms'),
        'E:\Repositorios\roms'
    ) | Where-Object { Test-Path -LiteralPath $_ }

    $candidates = @()
    foreach ($dir in $searchDirs) {
        foreach ($f in (Get-ChildItem -LiteralPath $dir -Filter '*.nds' -File -ErrorAction SilentlyContinue)) {
            $sha1 = (Get-FileHash -Algorithm SHA1 -LiteralPath $f.FullName).Hash.ToLower()
            $label = $Meta.roms.$sha1
            if (-not $label) { continue }
            $prio = 0
            if ($Meta.romMetadata.$sha1 -and $Meta.romMetadata.$sha1.priority) {
                $prio = [int]$Meta.romMetadata.$sha1.priority
            }
            $ptbr = if ($label -like '*PT-BR*') { 1 } else { 0 }
            $candidates += [pscustomobject]@{
                Path = $f.FullName
                Sha1 = $sha1
                Label = $label
                PtBr = $ptbr
                Priority = $prio
            }
        }
    }
    $picked = $candidates | Sort-Object -Property PtBr, Priority -Descending | Select-Object -First 1
    if (-not $picked) {
        Fail "No supported ROM found for $($Meta.name) in: $($searchDirs -join ', '). Pass -Rom / -PhRom / -StRom."
    }
    return $picked.Path
}

function Get-RomConfig([string] $RomPath, [object] $Meta, [string] $Prefix) {
    $sha1 = (Get-FileHash -Algorithm SHA1 -LiteralPath $RomPath).Hash.ToLower()
    if (-not $Meta.roms.$sha1) {
        Fail "ROM SHA-1 $sha1 is not listed in games\$Prefix\scripts\game.json"
    }
    $rm = $Meta.romMetadata.$sha1
    if ($rm -and $rm.config) { return [string]$rm.config }
    if ($rm -and $rm.gameCode) { return ([string]$rm.gameCode).ToLower() }
    return ([string]$Meta.gameCode).ToLower()
}

function Deploy-SwitchOutput([string] $NroPath, [string] $RomPath, [string] $DestDir, [string] $Stem, [string] $RomName) {
    New-Item -ItemType Directory -Force -Path "$DestDir\rom", "$DestDir\data" | Out-Null
    Copy-Item -LiteralPath $NroPath -Destination "$DestDir\$Stem.nro" -Force
    Copy-Item -LiteralPath $RomPath -Destination "$DestDir\rom\$RomName" -Force
}

function Ensure-DockerImage {
    $imgId = (docker images -q zelda-ds-switch-sdk:latest)
    if ($LASTEXITCODE -ne 0) { Fail 'docker CLI failed (is Docker Desktop running?)' }
    if (-not $imgId) {
        Write-Step 'Building Docker image zelda-ds-switch-sdk:latest...'
        docker build -t zelda-ds-switch-sdk:latest -f (Join-Path $Repo 'docker\Dockerfile.switch') (Join-Path $Repo 'docker')
        if ($LASTEXITCODE -ne 0) { Fail 'Docker image build failed' }
    }
}

function Build-SwitchGame([string] $GameKey, [string] $ExplicitRom) {
    $gameDir = Join-Path $Repo "games\$GameKey"
    $metaPath = Join-Path $gameDir 'scripts\game.json'
    if (-not (Test-Path -LiteralPath $metaPath)) { Fail "Missing metadata file: $metaPath" }
    $meta = Get-Content -LiteralPath $metaPath -Raw | ConvertFrom-Json

    $prefix = [string]$meta.cli.prefix
    $prefixUpper = $prefix.ToUpper()
    $stem = [string]$meta.cli.stem
    $romPath = Resolve-GameRom $gameDir $ExplicitRom $meta
    $sha1 = (Get-FileHash -Algorithm SHA1 -LiteralPath $romPath).Hash.ToLower()
    $shortHash = $sha1.Substring(0, 8)
    $cfgCode = Get-RomConfig $romPath $meta $prefix
    $targetRomName = if ($prefix -eq 'st') { 'bkie.nds' } else { "$cfgCode.nds" }

    Write-Step "=== $stem ($GameKey): $($meta.roms.$sha1) [$shortHash -> config/$cfgCode] ==="

    # 1. Host ntr-recomp.exe
    Import-MsvcEnv
    $hostBuildDir = Join-Path $gameDir 'build\release'
    if ($Clean -and (Test-Path $hostBuildDir)) {
        Remove-Item -Recurse -Force $hostBuildDir
    }
    Push-Location $gameDir
    try {
        if (-not (Test-Path (Join-Path $hostBuildDir 'build.ninja'))) {
            Write-Step "Configuring host release build ($GameKey)..."
            cmake --preset release "-D${prefixUpper}_ROM=$romPath"
            if ($LASTEXITCODE -ne 0) { Fail "CMake host configure failed for $GameKey" }
        }
        Write-Step "Building host ntr-recomp ($GameKey)..."
        cmake --build --preset release --target ntr-recomp
        if ($LASTEXITCODE -ne 0) { Fail "Building ntr-recomp failed for $GameKey" }
    } finally {
        Pop-Location
    }

    $recompExeObj = Get-ChildItem -Path $hostBuildDir -Filter 'ntr-recomp.exe' -Recurse -File | Select-Object -First 1
    if (-not $recompExeObj) { Fail "ntr-recomp.exe not found under $hostBuildDir" }

    # 2. Generate C shards for this ROM (re-generate if clean, ntr-recomp.exe, or config inputs are newer than func_table.c)
    $genRel = "build/switch-gen/$shortHash"
    $genDir = Join-Path $Repo $genRel
    $funcTable = Join-Path $genDir 'func_table.c'
    if ($Clean -and (Test-Path $genDir)) { Remove-Item -Recurse -Force $genDir }
    $needGen = -not (Test-Path $funcTable)
    $cfgDir = Join-Path $gameDir "frontend\config\$cfgCode"
    if (-not $needGen) {
        $genTime = (Get-Item $funcTable).LastWriteTimeUtc
        $inputs = @($recompExeObj.FullName, (Join-Path $cfgDir 'functions.txt'), (Join-Path $cfgDir 'hooks.txt'), (Join-Path $cfgDir 'regions.txt'))
        foreach ($inFile in $inputs) {
            if ((Test-Path -LiteralPath $inFile) -and (Get-Item -LiteralPath $inFile).LastWriteTimeUtc -gt $genTime) {
                $needGen = $true
                break
            }
        }
    }
    if ($needGen) {
        New-Item -ItemType Directory -Force -Path $genDir | Out-Null
        Write-Step "Generating C shards ($cfgCode, $shortHash)..."
        & $recompExeObj.FullName --rom $romPath --config (Join-Path $gameDir "frontend\config\$cfgCode") --out $genDir --report (Join-Path $genDir 'recomp_report.txt')
        if ($LASTEXITCODE -ne 0) { Fail "ntr-recomp failed for $GameKey" }
    } else {
        Write-Step "Reusing up-to-date C shards at $genRel"
    }

    # 3. Cross-compile NRO inside Docker devkitA64
    Ensure-DockerImage
    $switchRel = "build/switch-$GameKey"
    $switchBuildDir = Join-Path $Repo $switchRel
    if ($Clean -and (Test-Path $switchBuildDir)) { Remove-Item -Recurse -Force $switchBuildDir }

    $repoUnix = ($Repo -replace '\\', '/')
    Write-Step "Compiling $stem.nro inside Docker (devkitA64)..."
    $dockerCmd = "/opt/devkitpro/portlibs/switch/bin/aarch64-none-elf-cmake -S /work/games/$GameKey -B /work/$switchRel -G Ninja -DCMAKE_BUILD_TYPE=Release -D${prefixUpper}_GENERATED_DIR=/work/$genRel && cmake --build /work/$switchRel --parallel"
    docker run --rm -v "${repoUnix}:/work" zelda-ds-switch-sdk:latest bash -c $dockerCmd
    if ($LASTEXITCODE -ne 0) { Fail "Switch NRO build failed for $GameKey" }

    $nro = Join-Path $switchBuildDir "frontend\$stem.nro"
    if (-not (Test-Path -LiteralPath $nro)) { Fail "Build finished, but $nro was not found" }

    $outDir = Join-Path $OutBase $stem
    Deploy-SwitchOutput $nro $romPath $outDir $stem $targetRomName
    Write-Step "BUILT: $outDir\$stem.nro"

    if ($DeployEden) {
        $edenDir = Join-Path $env:APPDATA "eden\sdmc\switch\$stem"
        Deploy-SwitchOutput $nro $romPath $edenDir $stem $targetRomName
        Write-Step "DEPLOYED (Eden): $edenDir\$stem.nro"
    }
    if ($DeployRyujinx) {
        $ryuDir = Join-Path $env:APPDATA "Ryujinx\sdcard\switch\$stem"
        Deploy-SwitchOutput $nro $romPath $ryuDir $stem $targetRomName
        Write-Step "DEPLOYED (Ryujinx): $ryuDir\$stem.nro"
    }
}

if ($Rom -and $Game -eq 'all') {
    Fail '-Rom cannot be used with -Game all; pass -Game ph / -Game st or use -PhRom / -StRom.'
}

$targets = if ($Game -eq 'all') { @('ph', 'st') } else { @($Game) }
foreach ($g in $targets) {
    $explicit = if ($g -eq 'ph') { if ($PhRom) { $PhRom } else { $Rom } } else { if ($StRom) { $StRom } else { $Rom } }
    Build-SwitchGame $g $explicit
}
