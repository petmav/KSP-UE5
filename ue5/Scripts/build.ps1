# Builds a target from the command line. Examples:
#   .\build.ps1                         # KspUe5Editor Win64 Development
#   .\build.ps1 -Target KspUe5          # Development game
#   .\build.ps1 -Module KspCoreBridge   # one module of the editor target (plugin-only rebuild)
#   .\build.ps1 -MaxActions 6           # at most 6 compilers at a time
# With a source build of the engine the build stops with an error rather than recompile engine files; -AllowEngineChanges lets it (the
# Game target needs that once: a source build has no precompiled UnrealGame libraries, so the first one compiles the engine).
param([string]$Target = 'KspUe5Editor', [string]$Config = 'Development', [string]$Module = '', [string]$Label = '', [int]$MaxActions = 0, [switch]$AllowEngineChanges)
. "$PSScriptRoot\common.ps1"
Enter-HeavyRun "unreal build $Target $Module"
if ($MaxActions -le 0 -and $env:KSP_HEAVY_TURN) { $MaxActions = 8 }
$args2 = @($Target, 'Win64', $Config, "-Project=$Uproject", '-WaitMutex', '-NoHotReloadFromIDE')
if ($Module) { $args2 += "-Module=$Module" }
if ($MaxActions -gt 0) { $args2 += "-MaxParallelActions=$MaxActions" }
if ($UeIsSourceBuild -and -not $AllowEngineChanges) { $args2 += '-NoEngineChanges' }
$sw = [Diagnostics.Stopwatch]::StartNew()
& $BuildBat @args2
$rc = $LASTEXITCODE
# -Module leaves the editor's list of module files as it was: a project module that is new since the last full build has to be added to it,
# or the editor asks for a rebuild when it starts
$Manifest = Join-Path (Split-Path $Uproject) 'Binaries\Win64\UnrealEditor.modules'
if ($rc -eq 0 -and $Module -and $Config -eq 'Development' -and (Test-Path $Manifest)) {
    $list = Get-Content $Manifest -Raw | ConvertFrom-Json
    foreach ($name in (Get-Content $Uproject -Raw | ConvertFrom-Json).Modules.Name) {
        $dll = "UnrealEditor-$name.dll"
        if (-not $list.Modules.PSObject.Properties[$name] -and (Test-Path (Join-Path (Split-Path $Manifest) $dll))) {
            $list.Modules | Add-Member -NotePropertyName $name -NotePropertyValue $dll
            [IO.File]::WriteAllText($Manifest, ($list | ConvertTo-Json -Depth 5))
        }
    }
}
if (-not $Label) { $Label = "build $Target $Config" + $(if ($Module) { " -Module=$Module" } else { '' }) }
Write-Timing $Label $sw.Elapsed.TotalSeconds "rc=$rc"
Exit-HeavyRun
exit $rc
