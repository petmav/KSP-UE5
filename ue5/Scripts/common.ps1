# Shared paths and a timing logger for the ue5 helper scripts.
# The engine, first hit wins: $env:KSP_UE_ROOT, the launcher's default folder, a registered source build of the same version.
function Find-UeRoot([int]$Major, [int]$Minor) {
    if ($env:KSP_UE_ROOT) { return $env:KSP_UE_ROOT }
    $launcher = "C:\Program Files\Epic Games\UE_$Major.$Minor"
    if (Test-Path $launcher) { return $launcher }
    $builds = Get-ItemProperty 'HKCU:\Software\Epic Games\Unreal Engine\Builds' -ErrorAction SilentlyContinue
    if ($builds) {
        foreach ($p in $builds.PSObject.Properties) {
            if ($p.Name -like 'PS*') { continue }
            $version = Join-Path $p.Value 'Engine\Build\Build.version'
            if (-not (Test-Path $version)) { continue }
            $v = Get-Content $version -Raw | ConvertFrom-Json
            if ($v.MajorVersion -eq $Major -and $v.MinorVersion -eq $Minor) { return ($p.Value -replace '/', '\') }
        }
    }
    throw "Unreal Engine $Major.$Minor not found: set KSP_UE_ROOT to the folder that contains Engine\"
}
$Global:UeRoot   = Find-UeRoot 5 8
# A source build may recompile itself when a project is built against it; an installed build cannot.
$Global:UeIsSourceBuild = -not (Test-Path (Join-Path $UeRoot 'Engine\Build\InstalledBuild.txt'))
$Global:Ubt      = Join-Path $UeRoot 'Engine\Binaries\DotNET\UnrealBuildTool\UnrealBuildTool.exe'
$Global:BuildBat = Join-Path $UeRoot 'Engine\Build\BatchFiles\Build.bat'
$Global:Editor   = Join-Path $UeRoot 'Engine\Binaries\Win64\UnrealEditor.exe'
$Global:EditorCmd = Join-Path $UeRoot 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$Global:ProjRoot = Split-Path -Parent $PSScriptRoot
$Global:Uproject = Join-Path $ProjRoot 'KspUe5.uproject'
$Global:TimingLog = Join-Path $ProjRoot 'timings.log'

# The editor argument for the game copy. The shell looks in decompiled\KSP-dev of its own checkout; a git worktree has none (gitignored), so it
# uses the one of the main checkout. $env:KSP_GAME_ROOT overrides both. $null when there is nothing to say.
function Get-GameRootArgument {
    $repo = Split-Path -Parent $ProjRoot
    $root = $env:KSP_GAME_ROOT
    if (-not $root) {
        if (Test-Path (Join-Path $repo 'decompiled\KSP-dev\GameData')) { return $null }
        $gitDir = & git -C $repo rev-parse --path-format=absolute --git-common-dir 2>$null
        if (-not $gitDir) { return $null }
        $root = Join-Path (Split-Path -Parent $gitDir) 'decompiled\KSP-dev'
    }
    if (-not (Test-Path (Join-Path $root 'GameData'))) { return $null }
    return "-KspGameRoot=$($root -replace '\\', '/')"
}

# Enter-HeavyRun / Exit-HeavyRun: one heavy run (build, test suite, Unreal) at a time on this PC, for all worktrees
. (Join-Path (Split-Path -Parent $ProjRoot) 'core\tools\heavy_run.ps1')

function Write-Timing([string]$What, [double]$Seconds, [string]$Extra = '') {
    $line = '{0:yyyy-MM-dd HH:mm:ss}  {1,-44} {2,9:N1} s  {3}' -f (Get-Date), $What, $Seconds, $Extra
    Add-Content -Path $TimingLog -Value $line -Encoding utf8
    Write-Host "TIMING $line"
}
