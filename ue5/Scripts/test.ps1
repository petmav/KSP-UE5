# Runs the KspUe5 automation tests headless (no GPU: -nullrhi) and prints the result lines.
# -Render: run with a renderer (-RenderOffscreen) for the tests that read pixels back (KspUe5.Sky).
param([string]$Filter = 'KspUe5', [string]$Label = 'headless automation tests', [switch]$Render)
. "$PSScriptRoot\common.ps1"
Enter-HeavyRun "unreal test $Filter$(if ($Render) { ' rendered' })"
# is this test one of those the filter names? (several groups are joined with +)
function Test-Wanted([string]$Name) { @($Filter.Split('+') | Where-Object { $Name -like "$_*" }).Count -gt 0 }
$log = Join-Path $ProjRoot 'Saved\Logs\automation.log'
$report = Join-Path $ProjRoot 'Saved\Automation'
# The ctest twin of KspUe5.Bridge.JoltStep: steps the same core scenario through the same test ABI and writes its hash to
# core\build\RelWithDebInfo\kspcore_jolt_step.txt, which the automation test compares with. Re-run it every time so the file
# always belongs to the kspcore.lib that is linked (skipped when the core was not built).
$coreBuild = Join-Path (Split-Path -Parent $ProjRoot) 'core\build\RelWithDebInfo'
$lib = Get-Item (Join-Path $coreBuild 'kspcore.lib') -ErrorAction SilentlyContinue
$bridge = Get-Item (Join-Path $ProjRoot 'Plugins\KspCoreBridge\Binaries\Win64\UnrealEditor-KspCoreBridge.dll') -ErrorAction SilentlyContinue
if ($lib -and $bridge -and $lib.LastWriteTimeUtc -gt $bridge.LastWriteTimeUtc) { Write-Warning 'kspcore.lib is newer than the bridge: run build.ps1 first, Unreal has the older core' }
$twin = Join-Path $coreBuild 'tests\capi_jolt_step.exe'
if (Test-Path $twin) { & $twin (Join-Path $coreBuild 'kspcore_jolt_step.txt') 200 | Select-Object -Last 1 }
# The ctest twin of KspUe5.Slice.HeadlessParity (ctest capi.flight_slice, same arguments as core\tests\CMakeLists.txt): flies PhysProf-M2
# through the C ABI and writes the final state hash to tests\capi_flight_slice_work\final.hash (about 15 s).
$slice = Join-Path $coreBuild 'tests\capi_flight_slice.exe'
if ((Test-Path $slice) -and ((Test-Wanted 'KspUe5.Slice.HeadlessParity') -or (Test-Wanted 'KspUe5.Input.DeviceParity'))) {
    $repo = Split-Path -Parent $ProjRoot
    $work = Join-Path $coreBuild 'tests\capi_flight_slice_work'
    New-Item -ItemType Directory -Force -Path $work | Out-Null
    & $slice "$repo\core\testdata\GameData-mirror" "$repo\core\data" "$repo\core\tests\data" "$work\ksp\saves" `
        "$repo\analysis\physics\craft\PhysProf-M2.craft" "$repo\core\tests\data\c10_states.csv" "$work\final.hash" | Select-Object -Last 1
}
# The ctest twin of KspUe5.Slice.KerbalXToOrbit (ctest capi.kerbalx_orbit): the same scripted pilot flies the Kerbal X to orbit through the
# C ABI and writes the final state hash and frame count to tests\capi_kerbalx_orbit_work\final.hash (about 30 s).
$orbit = Join-Path $coreBuild 'tests\capi_kerbalx_orbit.exe'
if ((Test-Path $orbit) -and (Test-Wanted 'KspUe5.Slice.KerbalXToOrbit')) {
    $repo = Split-Path -Parent $ProjRoot
    $work = Join-Path $coreBuild 'tests\capi_kerbalx_orbit_work'
    New-Item -ItemType Directory -Force -Path $work | Out-Null
    & $orbit "$repo\core\testdata\GameData-mirror" "$repo\core\data" "$repo\core\tests\data" "$work\ksp\saves" `
        "$repo\harness\inputs\Ships\VAB\Kerbal X.craft" "$work\final.hash" "$repo\core\tests\data\wp49b\audio_map.json" | Select-Object -Last 1
}
$sw = [Diagnostics.Stopwatch]::StartNew()
& $EditorCmd $Uproject "-ExecCmds=Automation RunTests $Filter; Quit" -unattended -nopause $(if ($Render) { '-RenderOffscreen' } else { '-nullrhi' }) -NoSound -NoSplash `
    "-ReportExportPath=$report" "-abslog=$log" $(Get-GameRootArgument) -log | Out-Null
$rc = $LASTEXITCODE
$secs = $sw.Elapsed.TotalSeconds
Select-String -Path $log -Pattern 'Test Completed|Result=|Error:|kspcore build info|max per-frame jitter|level \d+: edge|state hash|world tick|TEST COMPLETE|Tests? (Passed|Failed)' |
    ForEach-Object { $_.Line } | Select-Object -Last 40
Write-Timing $Label $secs "rc=$rc"
Exit-HeavyRun
exit $rc
